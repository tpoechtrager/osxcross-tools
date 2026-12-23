// lseek, pread, pwrite, ftruncate, fchmod, F_GETPATH and stdio's ftell and fseek on the standard descriptors when
// they are files (a redirection such as pcre2grep -m with stdin from a file). The exit code is the number of the
// first failed check.
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(n, c) do { if (!(c)) return n; } while (0)

int main(void) {
  char path[] = "/tmp/fs-std-seek.XXXXXX", buf[16], p[1024];
  int fd = mkstemp(path);

  CHECK(1, fd >= 0);
  CHECK(2, write(fd, "line1\nline2\nline3\n", 18) == 18);
  CHECK(3, dup2(fd, 0) == 0 && dup2(fd, 1) == 1);
  close(fd);

  CHECK(4, lseek(0, 0, SEEK_SET) == 0);
  CHECK(5, lseek(0, 0, SEEK_END) == 18);
  CHECK(6, lseek(1, 6, SEEK_SET) == 6);
  CHECK(7, pread(0, buf, 5, 12) == 5 && !memcmp(buf, "line3", 5));
  CHECK(8, pwrite(1, "LINE", 4, 6) == 4);
  CHECK(9, pread(0, buf, 5, 6) == 5 && !memcmp(buf, "LINE2", 5));
  CHECK(10, fchmod(0, 0600) == 0);
  CHECK(11, ftruncate(1, 12) == 0);
  CHECK(12, lseek(0, 0, SEEK_END) == 12);
  CHECK(13, fcntl(0, F_GETPATH, p) == 0 && strstr(p, "fs-std-seek.") != 0);

  // The way pcre2grep puts the file position back: ftell, read, fseek.
  CHECK(14, ftell(stdin) == 12 || fseek(stdin, 0, SEEK_SET) == 0);
  CHECK(15, fseek(stdin, 0, SEEK_SET) == 0 && ftell(stdin) == 0);
  CHECK(16, fread(buf, 1, 12, stdin) == 12);
  CHECK(17, fseek(stdin, 6, SEEK_SET) == 0 && ftell(stdin) == 6);
  CHECK(18, fflush(stdin) == 0 && lseek(0, 0, SEEK_CUR) == 6);
  unlink(path);
  return 0;
}
