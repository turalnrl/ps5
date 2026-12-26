// PKG acilanda /app0/assets/brauzer.elf faylini ELF loader-e gonderir
#include <arpa/inet.h>
#include <netinet/in.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

typedef struct { char reserved[45]; char message[3075]; } notify_t;
int sceKernelSendNotificationRequest(int, notify_t *, size_t, int);
int sceSystemServiceLoadExec(const char *, const char *const *);

static void notify(const char *msg) {
  notify_t n;
  memset(&n, 0, sizeof(n));
  snprintf(n.message, sizeof(n.message), "%s", msg);
  sceKernelSendNotificationRequest(0, &n, sizeof(n), 0);
}

static int send_elf(void) {
  FILE *f = fopen("/app0/assets/brauzer.elf", "rb");
  if (!f) return -1;
  int s = socket(AF_INET, SOCK_STREAM, 0);
  struct sockaddr_in a;
  memset(&a, 0, sizeof(a));
  a.sin_family = AF_INET;
  a.sin_port = htons(9021);
  a.sin_addr.s_addr = inet_addr("127.0.0.1");
  int ok = s >= 0 && !connect(s, (struct sockaddr *)&a, sizeof(a));
  static char buf[16384];
  size_t r;
  while (ok && (r = fread(buf, 1, sizeof(buf), f)) > 0)
    for (size_t i = 0; i < r;) {
      ssize_t w = write(s, buf + i, r - i);
      if (w <= 0) { ok = 0; break; }
      i += w;
    }
  if (s >= 0) close(s);
  fclose(f);
  return ok ? 0 : -1;
}

int main(void) {
  if (send_elf()) notify("Brauzer: 9021 loader-e gonderilmedi");
  sleep(3);
  sceSystemServiceLoadExec("exit", NULL);
  for (;;) sleep(1);
}
