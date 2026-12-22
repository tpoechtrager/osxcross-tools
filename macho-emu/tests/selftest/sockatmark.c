/* sockatmark() on a TCP connection with out of band data. The output is that of macOS 26. */
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

int main(void) {
  struct sockaddr_in s;
  socklen_t n = sizeof s;
  char c[8];
  memset(&s, 0, sizeof s);
  s.sin_family = AF_INET;
  s.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  int l = socket(AF_INET, SOCK_STREAM, 0);
  bind(l, (void*)&s, sizeof s);
  listen(l, 1);
  getsockname(l, (void*)&s, &n);
  int a = socket(AF_INET, SOCK_STREAM, 0);
  connect(a, (void*)&s, sizeof s);
  int b = accept(l, 0, 0);
  printf("nothing: %d\n", sockatmark(b));
  send(a, "ab", 2, 0);
  send(a, "!", 1, MSG_OOB);
  /* Wait for the out of band byte itself: the data before it can arrive first. */
  fd_set urgent;
  FD_ZERO(&urgent);
  FD_SET(b, &urgent);
  struct timeval limit = {5, 0};
  select(b + 1, 0, 0, &urgent, &limit);
  printf("before the mark: %d\n", sockatmark(b));
  printf("read: %d\n", (int)recv(b, c, sizeof c, 0));
  printf("at the mark: %d\n", sockatmark(b));
  printf("oob: %d %c\n", (int)recv(b, c, 1, MSG_OOB), c[0]);
  int r = sockatmark(-1);
  printf("bad descriptor: %d %d\n", r, errno);
  return 0;
}
