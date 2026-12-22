// pipe2 (macOS 27): the flags, the data and EINVAL for another flag. The exit code is the number of the first check
// that fails.
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

extern int pipe2(int*, int) __attribute__((weak_import));

static int n;
#define CHECK(c) do { n++; if (!(c)) return n; } while (0)

int main(void) {
  int p[2];
  char c;

  CHECK(pipe2 != 0);
  CHECK(pipe2(p, O_CLOEXEC | O_NONBLOCK) == 0);
  CHECK((fcntl(p[0], F_GETFD) & FD_CLOEXEC) && (fcntl(p[1], F_GETFD) & FD_CLOEXEC));
  CHECK((fcntl(p[0], F_GETFL) & O_NONBLOCK) && (fcntl(p[1], F_GETFL) & O_NONBLOCK));
  CHECK(read(p[0], &c, 1) == -1 && errno == EAGAIN);
  CHECK(write(p[1], "x", 1) == 1 && read(p[0], &c, 1) == 1 && c == 'x');
  CHECK(pipe2(p, O_APPEND) == -1 && errno == EINVAL);
  return 0;
}
