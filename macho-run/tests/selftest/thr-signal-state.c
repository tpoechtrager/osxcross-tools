/* What the kernel keeps about the signals of threads: the first handler of the program interrupts a call that already
   waits, and an ended thread neither takes a signal nor counts for the ones that all threads block. The exit code is
   the number of the first check that fails. */
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/resource.h>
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

static int fds[2];
static volatile int handled, result, error;

static void count(int sig) {
  (void)sig;
  handled++;
}

static void leave(int sig) {
  (void)sig;
  pthread_exit(NULL);
}

static void* reads(void* arg) {
  char c;
  result = (int)read(fds[0], &c, 1);
  error = errno;
  return arg;
}

static void* returns(void* arg) {
  return arg;
}

static void* waits(void* arg) {
  for (;;)
    pause();
  return arg;
}

static long switches(void) {
  struct rusage r;
  getrusage(RUSAGE_SELF, &r);
  return r.ru_nvcsw;
}

int main(void) {
  struct sigaction a;
  pthread_t t;
  sigset_t set;
  pid_t me = getpid(), p;
  long before;
  int i, sig = 0;

  CHECK(pipe(fds) == 0);
  CHECK(pthread_create(&t, NULL, reads, NULL) == 0);
  usleep(100000);
  memset(&a, 0, sizeof(a));
  a.sa_handler = count;
  CHECK(sigaction(SIGUSR1, &a, NULL) == 0);
  CHECK(pthread_kill(t, SIGUSR1) == 0);
  for (i = 0; i < 1000 && !handled; i++)
    usleep(1000);
  CHECK(handled == 1);
  CHECK(pthread_join(t, NULL) == 0);
  CHECK(result == -1 && error == EINTR);

  /* A thread that did not block the signal has ended: with SIGUSR1 pending, the process sleeps. */
  sigemptyset(&set);
  sigaddset(&set, SIGUSR1);
  CHECK(pthread_sigmask(SIG_BLOCK, &set, NULL) == 0);
  CHECK(kill(me, SIGUSR1) == 0);
  before = switches();
  usleep(300000);
  CHECK(switches() - before < 100);
  CHECK(sigwait(&set, &sig) == 0 && sig == SIGUSR1);

  /* From another process, with the default action. */
  a.sa_handler = SIG_DFL;
  CHECK(sigaction(SIGUSR1, &a, NULL) == 0);
  p = fork();
  if (!p) {
    kill(me, SIGUSR1);
    _exit(0);
  }
  CHECK(p > 0 && sigwait(&set, &sig) == 0 && sig == SIGUSR1);
  CHECK(waitpid(p, NULL, 0) == p);

  /* Threads that end inside a handler, whose numbers the next ones get. */
  a.sa_handler = leave;
  CHECK(sigaction(SIGUSR2, &a, NULL) == 0);
  for (i = 0; i < 50; i++) {
    CHECK(pthread_create(&t, NULL, i % 2 ? returns : waits, NULL) == 0);
    if (i % 2 == 0)
      CHECK(pthread_kill(t, SIGUSR2) == 0);
    CHECK(pthread_join(t, NULL) == 0);
  }
  before = switches();
  CHECK(kill(me, SIGUSR1) == 0);
  usleep(300000);
  CHECK(switches() - before < 100);
  return 0;
}
