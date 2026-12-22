/* Sockets and fork: a child connects to its parent over TCP and passes a descriptor over an AF_UNIX socket pair. The
   parent waits in blocking calls. Needs the Unicorn loader (no fork in --native). */
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include "watchos-processes.h"

#define CHECK(c) do { if (!(c)) { printf("net-fork: line %d: %s (errno %d)\n", __LINE__, #c, errno); return __LINE__; } } while (0)

int main(void)
{
  struct sockaddr_in a;
  socklen_t len = sizeof a;
  int sv[2], pp[2];
  memset(&a, 0, sizeof a);
  a.sin_len = sizeof a;
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  int ls = socket(AF_INET, SOCK_STREAM, 0);
  CHECK(bind(ls, (struct sockaddr *) &a, sizeof a) == 0 && listen(ls, 1) == 0);
  CHECK(getsockname(ls, (struct sockaddr *) &a, &len) == 0);
  CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0 && pipe(pp) == 0);
  pid_t pid = fork();
  CHECK(pid >= 0);
  if (pid == 0) {
    int c = socket(AF_INET, SOCK_STREAM, 0);
    if (c < 0 || connect(c, (struct sockaddr *) &a, sizeof a)) _exit(10);
    usleep(30000);
    if (send(c, "from child", 10, 0) != 10) _exit(11);
    union { struct cmsghdr h; char b[CMSG_SPACE(sizeof(int))]; } u;
    struct msghdr m;
    char x = 'x';
    struct iovec iov = { &x, 1 };
    memset(&m, 0, sizeof m);
    memset(&u, 0, sizeof u);
    m.msg_iov = &iov;
    m.msg_iovlen = 1;
    m.msg_control = u.b;
    m.msg_controllen = sizeof u.b;
    struct cmsghdr *h = CMSG_FIRSTHDR(&m);
    h->cmsg_level = SOL_SOCKET;
    h->cmsg_type = SCM_RIGHTS;
    h->cmsg_len = CMSG_LEN(sizeof(int));
    memcpy(CMSG_DATA(h), &pp[1], sizeof(int));
    if (sendmsg(sv[0], &m, 0) != 1) _exit(12);
    _exit(0);
  }
  close(sv[0]);
  int s = accept(ls, 0, 0);
  CHECK(s >= 3);
  char buf[32];
  CHECK(recv(s, buf, sizeof buf, 0) == 10 && !memcmp(buf, "from child", 10));
  union { struct cmsghdr h; char b[CMSG_SPACE(sizeof(int))]; } u;
  struct msghdr m;
  char x;
  struct iovec iov = { &x, 1 };
  memset(&m, 0, sizeof m);
  memset(&u, 0, sizeof u);
  m.msg_iov = &iov;
  m.msg_iovlen = 1;
  m.msg_control = u.b;
  m.msg_controllen = sizeof u.b;
  CHECK(recvmsg(sv[1], &m, 0) == 1);
  struct cmsghdr *h = CMSG_FIRSTHDR(&m);
  CHECK(h && h->cmsg_type == SCM_RIGHTS);
  int fd;
  memcpy(&fd, CMSG_DATA(h), sizeof fd);
  CHECK(write(fd, "pipe!", 5) == 5);
  CHECK(read(pp[0], buf, sizeof buf) == 5 && !memcmp(buf, "pipe!", 5));
  int st;
  CHECK(waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0);
  CHECK(recv(s, buf, sizeof buf, 0) == 0); /* the child exited: its end is closed */
  puts("net-fork: ok");
  return 0;
}
