// F_GETPATH works for files and fails with EBADF for pipes and sockets (libuv uses this to tell a FIFO from a pipe).
// The exit code is the number of the first check that fails.
#include <errno.h>
#include <fcntl.h>
#include <sys/param.h>
#include <sys/socket.h>
#include <unistd.h>

static int n;
#define CHECK(c) do { n++; if (!(c)) return n; } while (0)

int main(void) {
  char path[MAXPATHLEN];
  int p[2], s[2], fd;

  CHECK((fd = open("/dev/null", O_RDONLY)) >= 0);
  CHECK(fcntl(fd, F_GETPATH, path) == 0 && path[0] == '/');
  CHECK(pipe(p) == 0);
  CHECK(fcntl(p[0], F_GETPATH, path) == -1 && errno == EBADF);
  CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, s) == 0);
  CHECK(fcntl(s[0], F_GETPATH, path) == -1 && errno == EBADF);
  return 0;
}
