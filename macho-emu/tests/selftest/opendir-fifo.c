/* opendir() of a FIFO or a regular file fails with ENOTDIR at once. The output is that of macOS 26. */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

int main(int argc, char** argv) {
  char fifo[1024];
  snprintf(fifo, sizeof fifo, "%s.fifo", argv[0]);
  unlink(fifo);
  if (mkfifo(fifo, 0600))
    return 1;
  errno = 0;
  DIR* d = opendir(fifo);
  printf("fifo: %d %d\n", d != 0, errno);
  errno = 0;
  d = opendir(argv[0]);
  printf("file: %d %d\n", d != 0, errno);
  unlink(fifo);
  return 0;
}
