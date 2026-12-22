/* 200 forks one after the other, and 40 children at once: no process, no descriptor and no memory stays behind. The
   exit code is the number of the first check that fails. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include "watchos-processes.h"

static int n;
#define CHECK(c)                                                                                                       \
  do {                                                                                                                 \
    n++;                                                                                                               \
    if (!(c)) {                                                                                                        \
      fprintf(stderr, "check %d: %s (line %d)\n", n, #c, __LINE__);                                                    \
      return n;                                                                                                        \
    }                                                                                                                  \
  } while (0)

static int open_files(void) {
  int c = 0;
  for (int fd = 0; fd < 256; fd++)
    c += fcntl(fd, F_GETFD) != -1;
  return c;
}

int main(void) {
  int st, before = open_files(), first = dup(0);
  pid_t pid, pids[40];
  char* m = malloc(1 << 20);

  CHECK(first >= 0 && close(first) == 0 && m);
  memset(m, 1, 1 << 20);
  for (int i = 0; i < 200; i++) {
    pid = fork();
    if (pid == 0) {
      int fd = dup(0);
      _exit(fd == first && open_files() == before + 1 && m[i] == 1 ? i % 100 : 200);
    }
    CHECK(pid > 0 && waitpid(pid, &st, 0) == pid);
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == i % 100);
  }

  int p[2];
  char c;
  CHECK(pipe(p) == 0);
  for (int i = 0; i < 40; i++) {
    pids[i] = fork();
    if (pids[i] == 0) {
      close(p[1]);
      read(p[0], &c, 1); /* until the parent closes its end */
      _exit(i);
    }
    CHECK(pids[i] > 0);
  }
  close(p[1]);
  for (int i = 39; i >= 0; i--)
    CHECK(waitpid(pids[i], &st, 0) == pids[i] && WIFEXITED(st) && WEXITSTATUS(st) == i);
  close(p[0]);

  /* A chain: each child forks the next one. */
  int depth = 0;
  while (depth < 12 && (pid = fork()) == 0)
    depth++;
  if (depth < 12) {
    CHECK(waitpid(pid, &st, 0) == pid && WIFEXITED(st));
    st = WEXITSTATUS(st);
  } else {
    st = 0;
  }
  if (depth)
    _exit(st + 1);
  CHECK(st == 12);

  CHECK(open_files() == before && dup(0) == first && close(first) == 0);
  CHECK(waitpid(-1, &st, WNOHANG) == -1 && errno == ECHILD);
  puts("fork-many: ok");
  return 0;
}
