// Descriptors in flight in a socket count against the descriptor limit of a sender. The runtime must still
// map memory after the program has lowered its limit below their number. The exit code is the number of the
// first check that fails.
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <unistd.h>

static int n;
#define CHECK(c) do { n++; if (!(c)) return n; } while (0)
#define FDS 64

int main(int argc, char** argv) {
  int sv[2], fds[FDS];
  CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
  for (int i = 0; i < FDS; i++) fds[i] = sv[0];

  char c = 0;
  union {
    struct cmsghdr h;
    char buf[CMSG_SPACE(sizeof fds)];
  } ctl;
  struct iovec iov = {&c, 1};
  struct msghdr msg = {0};
  msg.msg_iov = &iov;
  msg.msg_iovlen = 1;
  msg.msg_control = ctl.buf;
  msg.msg_controllen = sizeof ctl.buf;
  struct cmsghdr* h = CMSG_FIRSTHDR(&msg);
  h->cmsg_level = SOL_SOCKET;
  h->cmsg_type = SCM_RIGHTS;
  h->cmsg_len = CMSG_LEN(sizeof fds);
  memcpy(CMSG_DATA(h), fds, sizeof fds);
  CHECK(sendmsg(sv[0], &msg, 0) == 1);

  struct rlimit rl;
  CHECK(getrlimit(RLIMIT_NOFILE, &rl) == 0);
  rl.rlim_cur = 32;
  CHECK(setrlimit(RLIMIT_NOFILE, &rl) == 0);

  int fd = open(argv[0], O_RDONLY);
  CHECK(fd >= 0);
  void* p = mmap(0, 1 << 20, PROT_READ, MAP_PRIVATE, fd, 0);
  CHECK(p != MAP_FAILED);
  void* q = mmap(0, 1 << 24, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
  CHECK(q != MAP_FAILED);
  *(char*)q = 1;

  return 0;
}
