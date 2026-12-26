#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#define PORT 8080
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

static const char *PAGE =
  "<!doctype html><meta charset=utf-8>"
  "<meta name=viewport content='width=device-width'>"
  "<h2>Endirici</h2><form action=/get>"
  "<input name=url size=40 placeholder='http://...'> <button>Endir</button></form>";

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
  send_fmt(c, "HTTP/1.0 200 OK\r\nContent-Type: text/html; charset=utf-8\r\n\r\n%s", body);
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

/* Yalniz http://. Qaytarir: 0 ugurlu, -1 xeta */
static int download(const char *url) {
  char host[256], path[2048] = "/", port[8] = "80";
  if (strncmp(url, "http://", 7) || strpbrk(url, "\r\n ")) return -1;
  const char *p = url + 7, *slash = strchr(p, '/');
  size_t n = slash ? (size_t)(slash - p) : strlen(p);
  if (!n || n >= sizeof(host)) return -1;
  memcpy(host, p, n); host[n] = 0;
  if (slash) snprintf(path, sizeof(path), "%s", slash);
  char *colon = strchr(host, ':');
  if (colon) { *colon = 0; snprintf(port, sizeof(port), "%s", colon + 1); }

  struct addrinfo hints = {0}, *ai;
  hints.ai_family = AF_INET; hints.ai_socktype = SOCK_STREAM;
  if (getaddrinfo(host, port, &hints, &ai)) return -1;
  int s = socket(ai->ai_family, ai->ai_socktype, 0);
  int bad = s < 0 || connect(s, ai->ai_addr, ai->ai_addrlen);
  freeaddrinfo(ai);
  if (bad) { if (s >= 0) close(s); return -1; }
  send_fmt(s, "GET %s HTTP/1.0\r\nHost: %s\r\n\r\n", path, host);

  const char *name = strrchr(path, '/') + 1;
  char file[512];
  snprintf(file, sizeof(file), "%s/%.200s", DIR_OUT,
           (*name && *name != '.' && !strchr(name, '?')) ? name : "fayl.bin");

  FILE *in = fdopen(s, "r");
  char line[4096];
  long long size = -1, got = 0;
  int status = 0;
  if (fgets(line, sizeof(line), in)) sscanf(line, "%*s %d", &status);
  while (fgets(line, sizeof(line), in) && strcmp(line, "\r\n"))
    if (!strncasecmp(line, "Content-Length:", 15)) size = atoll(line + 15);
  FILE *out = status == 200 ? fopen(file, "wb") : NULL;
  if (!out) { fclose(in); return -1; }

  size_t r;
  int ok = 1;
  while ((r = fread(line, 1, sizeof(line), in)) > 0) {
    if (fwrite(line, 1, r, out) != r) { ok = 0; break; }
    got += r;
  }
  if (ferror(in) || (size >= 0 && got != size)) ok = 0;
  if (fclose(out)) ok = 0;
  fclose(in);
  return ok ? 0 : -1;
}

int main(void) {
  signal(SIGPIPE, SIG_IGN);
  mkdir(DIR_OUT, 0777);
  int srv = socket(AF_INET, SOCK_STREAM, 0), on = 1;
  setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
  struct sockaddr_in a = {0};
  a.sin_family = AF_INET; a.sin_port = htons(PORT);
  if (bind(srv, (struct sockaddr *)&a, sizeof(a)) || listen(srv, 4)) {
    notify("Endirici: 8080 portu acilmadi");
    return 1;
  }
  notify("Endirici isleyir: port 8080");
  sceUserServiceInitialize(0);
  if (sceSystemServiceLaunchWebBrowser("http://127.0.0.1:8080", NULL))
    notify("Brauzer acilmadi");

  for (;;) {
    int c = accept(srv, NULL, NULL);
    if (c < 0) continue;
    char req[4096] = {0};
    if (read(c, req, sizeof(req) - 1) > 0) {
      if (!strncmp(req, "GET /get?url=", 13)) {
        char *url = req + 13;
        url[strcspn(url, " &\r\n")] = 0;
        url_decode(url);
        notify("Endirme basladi");
        int err = download(url);
        notify(err ? "Endirme alinmadi" : "Endirildi: /data/downloads");
        reply(c, err ? "Xeta bas verdi. <a href=/>Geri</a>"
                     : "Endirildi! <a href=/>Geri</a>");
      } else reply(c, PAGE);
    }
    close(c);
  }
}
