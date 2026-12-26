/* A file of more than 4 GiB with a modification time after 2038, for tests/large-files.sh, which runs this with a
 * 32-bit macho-run. argv[1] is the file: 5 GiB, a hole but for "end" in its last three bytes. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#define SIZE (5LL << 30)
#define YEAR_2045 2366841600LL /* 2045-01-01 00:00 UTC */

static int failed(const char *what) {
  printf("%s: %s\n", what, strerror(errno));
  return 1;
}

int main(int argc, char **argv) {
  struct stat st;
  char end[4] = "";
  int fd, fails = 0;

  if (argc != 2) return 2;
  if (stat(argv[1], &st)) fails += failed("stat");
  else if (st.st_size != SIZE) fails += printf("stat: size %lld\n", (long long)st.st_size) > 0;
  /* A 32-bit program has a 32-bit time_t and cannot set such a time. */
  if (sizeof(time_t) == 8) {
    struct timeval times[2] = {{(time_t)YEAR_2045, 0}, {(time_t)YEAR_2045, 0}};
    if (utimes(argv[1], times)) fails += failed("utimes");
    else if (stat(argv[1], &st)) fails += failed("stat");
    else if (st.st_mtime != YEAR_2045) fails += printf("utimes: mtime %lld\n", (long long)st.st_mtime) > 0;
  }
  fd = open(argv[1], O_RDONLY);
  if (fd < 0) return failed("open");
  if (fstat(fd, &st)) fails += failed("fstat");
  else if (st.st_size != SIZE) fails += printf("fstat: size %lld\n", (long long)st.st_size) > 0;
  if (pread(fd, end, 3, SIZE - 3) != 3) fails += failed("pread");
  else if (strcmp(end, "end")) fails += printf("pread: \"%s\"\n", end) > 0;
  if (lseek(fd, -3, SEEK_END) != SIZE - 3) fails += failed("lseek");
  else if (read(fd, end, 3) != 3 || strcmp(end, "end")) fails += failed("read");
  close(fd);
  return fails != 0;
}
