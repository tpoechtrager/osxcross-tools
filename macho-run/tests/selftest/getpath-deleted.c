/* F_GETPATH of a removed file gives its name, as on macOS. */
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/param.h>
#include <unistd.h>

static int check(int fd, const char* name) {
  char path[MAXPATHLEN];

  if (fcntl(fd, F_GETPATH, path) || strlen(path) < strlen(name) || strcmp(path + strlen(path) - strlen(name), name)) {
    puts(name);
    return 1;
  }

  return 0;
}

int main(void) {
  int fd = open("getpath.tmp", O_RDWR | O_CREAT, 0600);

  if (fd < 0 || check(fd, "/getpath.tmp") || unlink("getpath.tmp") || check(fd, "/getpath.tmp"))
    return 1;

  /* A file with that name keeps it. */
  int other = open("getpath (deleted)", O_RDWR | O_CREAT, 0600);

  if (other < 0 || check(other, "/getpath (deleted)") || unlink("getpath (deleted)"))
    return 2;

  return 0;
}
