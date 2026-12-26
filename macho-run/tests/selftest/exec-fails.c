/* execve that fails in the program or only in the host: the call returns, and the calling thread and the other
   threads go on. An ELF file with an incomplete header is a case that the loader has to find out in advance in native
   mode. With BUSY=1, a script that is open for writing, which only the call of Linux refuses. The exit code is the
   number of the first check that fails. */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "watchos-processes.h"

static int n;
#define CHECK(c) do { n++; if (!(c)) { fprintf(stderr, "check %d: errno %d\n", n, errno); exit(n); } } while (0)

static atomic_long beats;
static atomic_int stop;
static char path[] = "/tmp/exec-fails.XXXXXX";
static int expected;

static void* beat(void* arg) {
  (void)arg;
  while (!atomic_load(&stop)) {
    atomic_fetch_add(&beats, 1);
    sched_yield();
  }
  return NULL;
}

static void goesOn(void) { /* the thread of beat() */
  const long before = atomic_load(&beats);
  while (atomic_load(&beats) < before + 100)
    sched_yield();
}

static void fails(void) {
  char* argv[] = {path, 0};
  char* envp[] = {0};

  errno = 0;
  CHECK(execve(path, argv, envp) == -1 && errno == expected);
  goesOn();
}

static void* other(void* arg) {
  (void)arg;
  fails();
  return NULL;
}

static void both(void) {
  pthread_t t;

  fails();
  CHECK(pthread_create(&t, NULL, other, NULL) == 0);
  CHECK(pthread_join(t, NULL) == 0);
  goesOn();
}

int main(void) {
  pthread_t t;
  int fd = mkstemp(path);

  CHECK(fd >= 0 && write(fd, "\177ELF\2\1\1", 7) == 7 && close(fd) == 0 && chmod(path, 0755) == 0);
  CHECK(pthread_create(&t, NULL, beat, NULL) == 0);
  expected = ENOEXEC;
  both();

  if (getenv("BUSY")) {
    static const char script[] = "#!/bin/sh\necho 'limit exec-fails: the host runs a file that is open for writing'\n";

    fd = open(path, O_WRONLY | O_TRUNC);
    CHECK(fd >= 0 && write(fd, script, sizeof script - 1) == sizeof script - 1);
    expected = ETXTBSY;
    both();
    CHECK(close(fd) == 0);
  }

  atomic_store(&stop, 1);
  CHECK(pthread_join(t, NULL) == 0);
  unlink(path);
  puts("exec-fails: ok");
  return 0;
}
