/* The CPU time of a child that has ended is in the usage of wait4 and in getrusage(RUSAGE_CHILDREN): a child of
   fork, of vfork, of posix_spawn, one that execs a program, and a grandchild. Run with "work" as argument, the
   program only uses CPU time. */
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#include "watchos-processes.h"

extern char** environ;

#define WORK_MS 400

static long ms(const struct rusage* u) {
  return (long)(u->ru_utime.tv_sec + u->ru_stime.tv_sec) * 1000 + (u->ru_utime.tv_usec + u->ru_stime.tv_usec) / 1000;
}

static void work(void) {
  struct rusage u;
  volatile unsigned x = 0;

  do {
    for (int i = 0; i < 20000000; i++)
      x += i;
    getrusage(RUSAGE_SELF, &u);
  } while (ms(&u) < WORK_MS);
}

static long children(void) {
  struct rusage u;

  getrusage(RUSAGE_CHILDREN, &u);
  return ms(&u);
}

static int failures;

static void reap(const char* what, pid_t pid, long before) {
  struct rusage u;
  int status = -1;
  int ok = pid > 0 && wait4(pid, &status, 0, &u) == pid && status == 0;
  long waited = ok ? ms(&u) : -1, added = children() - before;

  /* The times of the kernel are those of its clock ticks. */
  ok = ok && waited >= WORK_MS * 3 / 4 && added >= WORK_MS * 3 / 4 && added <= waited + 100 && waited <= added + 100;
  if (!ok || getenv("SHOW"))
    printf("%s: status %d, wait4 %ld ms, RUSAGE_CHILDREN +%ld ms\n", what, status, waited, added);
  failures += !ok;
}

int main(int argc, char** argv) {
  char* args[] = {argv[0], "work", NULL};
  long before;
  pid_t pid;

  if (argc > 1 && !strcmp(argv[1], "work")) {
    work();
    return 0;
  }

  if (children() != 0) {
    printf("RUSAGE_CHILDREN is not 0 at the start\n");
    failures++;
  }

  before = children();
  pid = fork();
  if (pid == 0) {
    work();
    _exit(0);
  }
  reap("fork", pid, before);

  before = children();
  pid = vfork();
  if (pid == 0) {
    work();
    _exit(0);
  }
  reap("vfork", pid, before);

  before = children();
  if (posix_spawn(&pid, argv[0], NULL, NULL, args, environ))
    pid = -1;
  reap("posix_spawn", pid, before);

  before = children();
  pid = fork();
  if (pid == 0) {
    execv(argv[0], args);
    _exit(1);
  }
  reap("fork and exec", pid, before);

  /* The child waits for the work of its own child: both count. */
  before = children();
  pid = fork();
  if (pid == 0) {
    pid_t p = fork();
    int status = -1;

    if (p == 0) {
      work();
      _exit(0);
    }
    _exit(waitpid(p, &status, 0) != p || status != 0 || children() < WORK_MS * 3 / 4);
  }
  reap("grandchild", pid, before);

  puts(failures ? "children-time: failed" : "children-time: ok");
  return failures != 0;
}
