/* A shared memory object by name in two processes: the child writes what the parent reads, and the parent's unlink
   removes the name for a program started later. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include "watchos-processes.h"

static int n;
#define CHECK(c) do { n++; if (!(c)) { printf("check %d: errno %d\n", n, errno); return n; } } while (0)

static char* map(int fd) {
  return mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
}

int main(void) {
  char name[32];
  int st;

  snprintf(name, sizeof name, "/shmp%d/../x", (int)getpid());
  CHECK(shm_open(name, O_RDWR) == -1 && errno == ENOENT);
  pid_t pid = fork();
  if (pid == 0) {
    int fd = shm_open(name, O_CREAT | O_EXCL | O_RDWR, 0600);
    char* m;
    if (fd < 0 || ftruncate(fd, 4096) || (m = map(fd)) == MAP_FAILED)
      _exit(1);
    strcpy(m, "from the child");
    _exit(0);
  }
  CHECK(pid > 0 && waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0);
  int fd = shm_open(name, O_RDWR);
  CHECK(fd >= 0);
  char* m = map(fd);
  CHECK(m != MAP_FAILED);
  printf("parent reads %s\n", m);
  CHECK(shm_unlink(name) == 0);
  CHECK(shm_unlink(name) == -1 && errno == ENOENT);
  CHECK(shm_open(name, O_RDWR) == -1 && errno == ENOENT);
  return 0;
}
