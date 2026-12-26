#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#define PORT 8090
#define DIR_OUT "/data/downloads"

typedef struct {
  char reserved[45];
  char message[3075];
} notify_t;

int sceKernelSendNotificationRequest(int, notify_t*, unsigned long, int);

int sceUserServiceInitialize(void *);
int sceSystemServiceLaunchWebBrowser(const char *, void *);

static void notify(const char *msg) {
  notify_t n;
  memset(&n, 0, sizeof(n));
  snprintf(n.message, sizeof(n.message), "%s", msg);
  sceKernelSendNotificationRequest(0, &n, sizeof(n), 0);
}

#define CSS "<meta charset=utf-8><meta name=viewport content='width=device-width'>" \
  "<style>body{background:#0f1420;color:#eef;font:22px sans-serif;max-width:800px;margin:auto;padding:24px}" \
  "h2{color:#6cf}form{display:flex;margin:12px 0}input{flex:1;font-size:22px;padding:14px;border:0;border-radius:10px;background:#222b40;color:#fff}" \
  "button,.k{font-size:22px;padding:14px 24px;margin-left:10px;border:0;border-radius:10px;background:#2a6df4;color:#fff;text-decoration:none}" \
  ".k{display:inline-block;margin:8px 8px 8px 0;background:#222b40}progress{width:100%;height:28px}" \
  ":focus{outline:4px solid #fc3}</style>"

static const char *PAGE =
  "<!doctype html>" CSS
  "<h2>Brauzer</h2>"
  "<p><button onclick=\"var e=document.documentElement,f=e.requestFullscreen||e.webkitRequestFullscreen;"
  "if(f)f.call(e);else this.textContent='Tam ekran desteklenmir'\">Tam ekran</button></p>"
  "<form onsubmit=\"var u=this.u.value.trim();"
  "location.href=/^https?:/i.test(u)?u:'https://'+u;return false\">"
  "<input name=u size=40 placeholder='sayt.com'> <button>Ac</button></form>"
  "<form action=https://www.google.com/search>"
  "<input name=q size=40 placeholder='Google axtaris'> <button>Axtar</button></form>"
  "<p><a href=https://www.google.com class=k>Google</a>"
  "<a href=https://www.youtube.com class=k>YouTube</a>"
  "<a href=https://github.com class=k>GitHub</a></p>"
  "<h2>Endirici</h2><form action=/get>"
  "<input name=url size=40 placeholder='https://...'> <button>Endir</button></form>"
  "<p><a class=k href=/status>Endirme gedisati</a></p>";

static void send_fmt(int fd, const char *fmt, ...) {
  char buf[4096];
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  if (n >= (int)sizeof(buf)) n = sizeof(buf) - 1;
  for (int i = 0; i < n;) {
    ssize_t w = write(fd, buf + i, n - i);
    if (w <= 0) return;
    i += w;
  }
}

static void reply(int c, const char *body) {
  send_fmt(c, "HTTP/1.0 200 OK\r\nContent-Type: text/html; charset=utf-8\r\n\r\n");
  for (size_t i = 0, n = strlen(body); i < n;) {
    ssize_t w = write(c, body + i, n - i);
    if (w <= 0) return;
    i += w;
  }
}

static void url_decode(char *s) {
  char *o = s;
  for (; *s; s++) {
    if (*s == '%' && s[1] && s[2]) {
      char h[3] = {s[1], s[2], 0};
      *o++ = (char)strtol(h, NULL, 16);
      s += 2;
    } else *o++ = *s;
  }
  *o = 0;
}

int sceNetInit(void);
int sceNetPoolCreate(const char *, int, int);
int sceSslInit(size_t);
int sceHttp2Init(int, int, size_t, int);
int sceHttp2CreateTemplate(int, const char *, int, int);
int sceHttp2CreateRequestWithURL(int, const char *, const char *, uint64_t);
int sceHttp2DeleteRequest(int);
int sceHttp2SendRequest(int, const void *, size_t);
int sceHttp2GetStatusCode(int, int *);
int sceHttp2ReadData(int, void *, size_t);

int sceHttp2AddRequestHeader(int, const char *, const char *, uint32_t);
int sceHttp2GetResponseContentLength(int, int *, uint64_t *);

static int tmpl = -1;

/* iki thread arasinda paylasilan veziyyet */
enum { BOS, GEDIR, HAZIR, XETA, LEGV, DURDU };
static atomic_int state = BOS, cancel_req = 0, pause_req = 0;
static atomic_llong done_bytes = 0, total_bytes = 0, started = 0;
static char job_url[2048];
#define LAST DIR_OUT "/.son" /* son link: restartdan sonra davam ucun */

static void save_text(const char *path, const char *text) {
  FILE *f = fopen(path, "w");
  if (f) { fputs(text, f); fclose(f); }
}

static void load_text(const char *path, char *out, int size) {
  out[0] = 0;
  FILE *f = fopen(path, "r");
  if (f) { if (!fgets(out, size, f)) out[0] = 0; fclose(f); }
}

static void http_init(void) {
  sceNetInit();
  int pool = sceNetPoolCreate("endirici", 64 * 1024, 0);
  int ssl = sceSslInit(512 * 1024);
  int ctx = sceHttp2Init(pool, ssl, 512 * 1024, 1);
  tmpl = sceHttp2CreateTemplate(ctx, "endirici/1.0", 3, 1);
  if (tmpl < 0) notify("HTTP hazirlanmadi");
}

/* Linkin sonundan fayl adi; ? ve # hissesi atilir */
static void file_name(const char *url, char *out, size_t size) {
  char tmp[2048];
  snprintf(tmp, sizeof(tmp), "%s", url);
  tmp[strcspn(tmp, "?#")] = 0;
  const char *p = strstr(tmp, "://");
  p = p ? p + 3 : tmp;
  const char *slash = strrchr(p, '/');
  const char *name = slash ? slash + 1 : "";
  snprintf(out, size, "%.200s", (*name && *name != '.') ? name : "fayl.bin");
}

/* Bir cehd. Qaytarir: 0 hazir, 1 yeniden cehd etmek olar, -1 xeta */
static int download_once(const char *url) {
  if (strncmp(url, "http://", 7) && strncmp(url, "https://", 8)) return -1;
  char name[256], file[512], part[520], meta[530], old[2048];
  file_name(url, name, sizeof(name));
  snprintf(file, sizeof(file), "%s/%s", DIR_OUT, name);
  snprintf(part, sizeof(part), "%s.part", file);
  snprintf(meta, sizeof(meta), "%s.url", part);

  /* yalniz eyni linkin yarimciq fayli davam etdirilir */
  long long have = 0;
  struct stat sb;
  load_text(meta, old, sizeof(old));
  if (!strcmp(old, url) && !stat(part, &sb)) have = sb.st_size;

  int req = sceHttp2CreateRequestWithURL(tmpl, "GET", url, 0);
  if (req < 0) return 1;
  if (have) {
    char range[64];
    snprintf(range, sizeof(range), "bytes=%lld-", have);
    sceHttp2AddRequestHeader(req, "Range", range, 0);
  }
  int status = 0;
  if (sceHttp2SendRequest(req, NULL, 0) || sceHttp2GetStatusCode(req, &status)) {
    sceHttp2DeleteRequest(req);
    return 1;
  }
  if (status != 200 && status != 206) {
    char m[64];
    snprintf(m, sizeof(m), "Server cavabi: %d", status);
    notify(m);
    sceHttp2DeleteRequest(req);
    if (status == 416) { remove(part); return 1; } /* bastan basla */
    return status >= 500 ? 1 : -1;
  }
  if (status == 200) have = 0; /* server davami desteklemir */

  int res = -1;
  uint64_t len = 0;
  total_bytes = 0;
  if (!sceHttp2GetResponseContentLength(req, &res, &len) && res == 0)
    total_bytes = have + (long long)len;

  save_text(meta, url);
  FILE *out = fopen(part, have ? "ab" : "wb");
  if (!out) { sceHttp2DeleteRequest(req); return -1; }

  static char buf[64 * 1024];
  long long got = have;
  done_bytes = got;
  int r, result = 0;
  while ((r = sceHttp2ReadData(req, buf, sizeof(buf))) > 0) {
    if (fwrite(buf, 1, r, out) != (size_t)r) { result = -1; break; }
    got += r;
    done_bytes = got;
    if (cancel_req || pause_req) { result = -1; break; }
  }
  if (!result && (r < 0 || (total_bytes > 0 && got < total_bytes))) result = 1;
  if (fclose(out)) result = -1;
  sceHttp2DeleteRequest(req);
  if (!result && rename(part, file)) result = -1;
  if (!result || cancel_req) { remove(meta); if (cancel_req) remove(part); }
  return result;
}

/* baglanti kesilse 10 defeye qeder ozu davam edir */
static int download(const char *url) {
  int tries = 0;
  for (;;) {
    long long before = done_bytes;
    int r = download_once(url);
    if (r <= 0) return r;
    if (done_bytes > before) tries = 0;
    if (++tries > 10) return -1;
    notify("Baglanti kesildi, yeniden cehd edilir");
    for (int i = 0; i < 5; i++) {
      if (cancel_req || pause_req) return -1;
      sleep(1);
    }
  }
}

static void *worker(void *arg) {
  (void)arg;
  notify("Endirme basladi");
  int err = download(job_url);
  state = !err ? HAZIR : cancel_req ? LEGV : pause_req ? DURDU : XETA;
  notify(!err ? "Endirildi: /data/downloads"
              : cancel_req ? "Endirme legv edildi"
              : pause_req ? "Endirme dayandirildi" : "Endirme alinmadi");
  return NULL;
}

static void start_download(const char *url) {
  if (state == GEDIR) return; /* bir defeye bir fayl */
  snprintf(job_url, sizeof(job_url), "%s", url);
  done_bytes = 0; total_bytes = 0; cancel_req = 0; pause_req = 0;
  save_text(LAST, job_url);
  started = time(NULL);
  state = GEDIR;
  pthread_t t;
  if (pthread_create(&t, NULL, worker, NULL)) state = XETA;
  else pthread_detach(t);
}

static void status_page(int c) {
  int st = state;
  long long got = done_bytes, all = total_bytes;
  long long sec = time(NULL) - started; /* suret: bu sessiya */
  double mb = got / 1048576.0;
  send_fmt(c, "HTTP/1.0 200 OK\r\nContent-Type: text/html; charset=utf-8\r\n\r\n"
              "<!doctype html>" CSS "%s",
           st == GEDIR ? "<meta http-equiv=refresh content=2>" : "");
  if (st == GEDIR) {
    send_fmt(c, "<h2>Endirilir</h2>");
    if (all > 0)
      send_fmt(c, "<progress max=100 value=%lld ></progress>"
                  "<p>%lld%% - %.1f / %.1f MB</p>",
               got * 100 / all, got * 100 / all, mb, all / 1048576.0);
    else
      send_fmt(c, "<p>%.1f MB (umumi olcu bilinmir)</p>", mb);
    send_fmt(c, "<p>Suret: %.1f MB/s</p><p><a class=k href=/pause>Dayandir</a><a class=k href=/cancel>Legv et</a></p>",
             sec > 0 ? mb / sec : 0.0);
  } else {
    send_fmt(c, "<h2>%s</h2>", st == HAZIR ? "Endirildi" : st == LEGV ? "Legv edildi"
                              : st == XETA ? "Xeta bas verdi"
                              : st == DURDU ? "Dayandirilib" : "Endirme yoxdur");
    if (st == DURDU || st == XETA || st == BOS)
      send_fmt(c, "<p><a class=k href=/resume>Davam et</a></p>");
  }
  send_fmt(c, "<p><a class=k href=/>Ana sehife</a></p>");
}

int main(void) {
  signal(SIGPIPE, SIG_IGN);
  mkdir(DIR_OUT, 0777);
  http_init();
  int srv = socket(AF_INET, SOCK_STREAM, 0), on = 1;
  setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
  struct sockaddr_in a = {0};
  a.sin_family = AF_INET;
  int port = PORT, bound = 0;
  for (; port < PORT + 10; port++) { /* bos port axtar */
    a.sin_port = htons(port);
    if (!bind(srv, (struct sockaddr *)&a, sizeof(a))) { bound = 1; break; }
  }
  if (!bound || listen(srv, 4)) {
    notify("Endirici: bos port tapilmadi");
    return 1;
  }
  char msg[64], home[64];
  snprintf(msg, sizeof(msg), "Endirici isleyir: port %d", port);
  snprintf(home, sizeof(home), "http://127.0.0.1:%d", port);
  notify(msg);
  sceUserServiceInitialize(0);
  if (sceSystemServiceLaunchWebBrowser(home, NULL))
    notify("Brauzer acilmadi");

  for (;;) {
    int c = accept(srv, NULL, NULL);
    if (c < 0) continue;
    struct timeval tv = {2, 0}; /* bos baglanti serveri ilisdirmesin */
    setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    char req[4096] = {0};
    if (read(c, req, sizeof(req) - 1) > 0) {
      if (!strncmp(req, "GET /get?url=", 13)) {
        char *url = req + 13;
        url[strcspn(url, " &\r\n")] = 0;
        url_decode(url);
        start_download(url);
        send_fmt(c, "HTTP/1.0 303 See Other\r\nLocation: /status\r\n\r\n");
      } else if (!strncmp(req, "GET /status", 11)) {
        status_page(c);
      } else if (!strncmp(req, "GET /cancel", 11)) {
        cancel_req = 1;
        if (state == DURDU || state == XETA) { /* yarimciq fayli sil */
          char name[256], part[520], meta[530];
          file_name(job_url, name, sizeof(name));
          snprintf(part, sizeof(part), "%s/%s.part", DIR_OUT, name);
          snprintf(meta, sizeof(meta), "%s.url", part);
          remove(part); remove(meta); remove(LAST);
          state = LEGV;
        }
        send_fmt(c, "HTTP/1.0 303 See Other\r\nLocation: /status\r\n\r\n");
      } else if (!strncmp(req, "GET /pause", 10)) {
        pause_req = 1;
        send_fmt(c, "HTTP/1.0 303 See Other\r\nLocation: /status\r\n\r\n");
      } else if (!strncmp(req, "GET /resume", 11)) {
        char url[2048];
        load_text(LAST, url, sizeof(url));
        if (*url) start_download(url);
        send_fmt(c, "HTTP/1.0 303 See Other\r\nLocation: /status\r\n\r\n");
      } else reply(c, PAGE);
    }
    close(c);
  }
}
