// A Unix stream socket whose peer closed with unread data: the end of the stream and EPIPE, as on macOS 26 (Linux
// reports ECONNRESET). The exit code is the number of the first check that fails.
#include <errno.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

static int n;
#define CHECK(c) do { n++; if (!(c)) return n; } while (0)

// A socket pair whose second end wrote WROTE bytes, got 3 and closed without reading them.
static int closed_peer(int wrote) {
  int s[2];
  if (socketpair(AF_UNIX, SOCK_STREAM, 0, s) || (wrote && write(s[1], "x", 1) != 1) || write(s[0], "foo", 3) != 3 ||
      close(s[1]))
    return -1;
  return s[0];
}

int main(void) {
  char b[8];
  struct iovec v = {b, sizeof b};
  struct msghdr m = {0};
  int fd;

  signal(SIGPIPE, SIG_IGN);
  m.msg_iov = &v;
  m.msg_iovlen = 1;
  CHECK((fd = closed_peer(0)) >= 0);
  CHECK(read(fd, b, sizeof b) == 0 && read(fd, b, sizeof b) == 0);
  CHECK(write(fd, "a", 1) == -1 && errno == EPIPE);
  CHECK((fd = closed_peer(0)) >= 0);
  CHECK(recv(fd, b, sizeof b, 0) == 0);
  CHECK((fd = closed_peer(0)) >= 0);
  CHECK(recvmsg(fd, &m, 0) == 0 && m.msg_flags == 0);
  CHECK((fd = closed_peer(1)) >= 0);
  CHECK(read(fd, b, sizeof b) == 1 && read(fd, b, sizeof b) == 0);
  CHECK((fd = closed_peer(0)) >= 0);
  CHECK(send(fd, "a", 1, 0) == -1 && errno == EPIPE);
  CHECK((fd = closed_peer(0)) >= 0);
  CHECK(write(fd, "a", 1) == -1 && errno == EPIPE);

  // A socket as standard descriptor works in both directions.
  int sv[2];
  CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0 && dup2(sv[1], 0) == 0 && dup2(sv[1], 2) == 2);
  CHECK(write(0, "in", 2) == 2 && read(sv[0], b, sizeof b) == 2);
  CHECK(write(sv[0], "er", 2) == 2 && read(2, b, sizeof b) == 2);
  return 0;
}
