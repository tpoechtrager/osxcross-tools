// shutdown of the two ends of a socketpair: after the peer has shut its write side, the other end can still shut its
// own (libevent's main/combined). After the peer has closed, shutdown fails with ENOTCONN. The exit code is the
// number of the first check that fails.
#include <errno.h>
#include <sys/socket.h>
#include <unistd.h>

static int n;
#define CHECK(c) do { n++; if (!(c)) return n; } while (0)

int main(void) {
  int s[2];
  char c;

  CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, s) == 0);
  CHECK(shutdown(s[0], SHUT_WR) == 0 && read(s[1], &c, 1) == 0);
  CHECK(shutdown(s[1], SHUT_WR) == 0 && read(s[0], &c, 1) == 0);
  close(s[0]);
  close(s[1]);
  CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, s) == 0 && close(s[1]) == 0);
  CHECK(shutdown(s[0], SHUT_WR) == -1 && errno == ENOTCONN);
  return 0;
}
