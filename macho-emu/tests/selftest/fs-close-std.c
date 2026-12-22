// close() of the standard descriptors: it succeeds once, the number is free for the next open, and a second
// close fails with EBADF. The exit code is the number of the first failed check.
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>

#define CHECK(n, c) do { if (!(c)) return n; } while (0)

int main(void) {
  int saved = dup(1);
  CHECK(1, saved > 2);
  CHECK(2, close(1) == 0);
  errno = 0;
  CHECK(3, close(1) == -1 && errno == EBADF);
  CHECK(4, write(1, "x", 1) == -1 && errno == EBADF);
  // The lowest free number is reused.
  CHECK(5, open("/dev/null", O_WRONLY) == 1);
  CHECK(6, write(1, "x", 1) == 1);
  CHECK(7, close(1) == 0);
  CHECK(8, dup2(saved, 1) == 1);
  CHECK(9, close(saved) == 0);
  // stdio: fclose(stdout) of a buffered stream reports success.
  CHECK(10, printf("") == 0);
  CHECK(11, fclose(stdout) == 0);
  int fd = open("/dev/null", O_RDONLY);
  CHECK(12, fd >= 0);
  CHECK(13, close(0) == 0);
  CHECK(14, close(2) == 0);
  errno = 0;
  CHECK(15, fcntl(2, F_GETFD) == -1 && errno == EBADF);
  return 0;
}
