/* pwrite and pwritev of a file opened with O_APPEND write at the offset, as on macOS; write appends. */
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/uio.h>
#include <unistd.h>

extern ssize_t pwritev(int, const struct iovec*, int, off_t);

int main(void) {
  char buf[32] = {0};
  struct iovec iov[2] = {{"C", 1}, {"D", 1}};
  int fd = open("pwrite-append.tmp", O_RDWR | O_CREAT | O_TRUNC | O_APPEND, 0600);

  if (fd < 0 || write(fd, "0123456789", 10) != 10)
    return 1;

  if (pwrite(fd, "ab", 2, 1) != 2 || pwritev(fd, iov, 2, 4) != 2 || write(fd, "!", 1) != 1)
    return 2;

  if (pread(fd, buf, sizeof buf - 1, 0) != 11 || strcmp(buf, "0ab3CD6789!")) {
    puts(buf);
    return 3;
  }

  unlink("pwrite-append.tmp");
  return 0;
}
