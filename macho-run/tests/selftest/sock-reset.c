/* Writes to a TCP socket without a peer: never connected (ENOTCONN), refused, reset by the peer or shut down
   (EPIPE). The output is that of macOS 26. */
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>
static void snd(const char* w, int fd) { for (int i = 0; i < 2; i++) { errno = 0; ssize_t r = send(fd, "x", 1, 0); printf("%s send %zd %d\n", w, r, r < 0 ? errno : 0); struct iovec v = {"y", 1}; struct msghdr m = {0}; m.msg_iov = &v; m.msg_iovlen = 1; errno = 0; r = sendmsg(fd, &m, 0); printf("%s sendmsg %zd %d\n", w, r, r < 0 ? errno : 0); errno=0; r = write(fd, "z", 1); printf("%s write %zd %d\n", w, r, r<0?errno:0); } }
/* Waits until data or the reset of the peer has arrived. */
static void hangup(int fd) {
  struct pollfd p = {fd, POLLIN, 0};
  poll(&p, 1, 5000);
}
static void addr(struct sockaddr_in* s) { memset(s, 0, sizeof *s); s->sin_family = AF_INET; s->sin_addr.s_addr = htonl(INADDR_LOOPBACK); }
static int lst(struct sockaddr_in* s) { int l = socket(AF_INET, SOCK_STREAM, 0); socklen_t n = sizeof *s; addr(s); bind(l, (void*)s, sizeof *s); listen(l, 1); getsockname(l, (void*)s, &n); return l; }
int main(void) {
  signal(SIGPIPE, SIG_IGN);
  struct sockaddr_in s; int l = lst(&s), c, a;
  c = socket(AF_INET, SOCK_STREAM, 0); snd("never", c); close(c);
  close(l); c = socket(AF_INET, SOCK_STREAM, 0); errno = 0; printf("connect %d\n", connect(c, (void*)&s, sizeof s)); snd("refused", c); close(c);
  l = lst(&s); c = socket(AF_INET, SOCK_STREAM, 0); connect(c, (void*)&s, sizeof s); a = accept(l, 0, 0); write(c, "q", 1); hangup(a); close(a); hangup(c); snd("reset client", c); close(c);
  c = socket(AF_INET, SOCK_STREAM, 0); connect(c, (void*)&s, sizeof s); a = accept(l, 0, 0); write(a, "q", 1); hangup(c); close(c); hangup(a); snd("reset accepted", a); close(a);
  c = socket(AF_INET, SOCK_STREAM, 0); connect(c, (void*)&s, sizeof s); a = accept(l, 0, 0); shutdown(c, SHUT_WR); snd("after own shutdown", c);
  c = socket(AF_INET, SOCK_STREAM, 0); snd("never shut", (shutdown(c, SHUT_WR), c));
  return 0;
}
