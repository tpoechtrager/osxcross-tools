/* Several threads in wait(): one gets the child, the others fail with ECHILD, as the last child is gone. The same for
   children of vfork that end at once, while another thread waits. The exit code is the number of the first check that
   fails. */
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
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

enum { Threads = 5, Rounds = 20, Children = 200 };
static int reaped, childless;
static volatile int handled;

static void* waits(void* arg) {
  int s;
  pid_t p = waitpid(arg ? 0 : -1, &s, 0);
  if (p > 0 && WIFEXITED(s) && WEXITSTATUS(s) == 7)
    __sync_fetch_and_add(&reaped, 1);
  if (p == -1 && errno == ECHILD)
    __sync_fetch_and_add(&childless, 1);
  return NULL;
}

static void* reaps(void* arg) {
  while (reaped < Children) {
    if (wait(NULL) > 0)
      reaped++;
    else if (errno == ECHILD)
      usleep(20);
  }
  return arg;
}

static void count(int sig) {
  (void)sig;
  handled++;
}

static void* waits_once(void* arg) {
  int s;
  errno = 0;
  *(int*)arg = wait(&s) == -1 ? errno : 0;
  return NULL;
}

int main(void) {
  pthread_t t[Threads];
  struct sigaction a;
  int i, r, error = -1, fds[2];
  char c;
  pid_t p;
  for (r = 0; r < Rounds; r++) {
    reaped = childless = 0;
    p = fork();
    if (!p) {
      usleep(r % 2 ? 0 : 10000);
      _exit(7);
    }
    CHECK(p > 0);
    for (i = 0; i < Threads; i++)
      CHECK(pthread_create(&t[i], NULL, waits, i % 2 ? t : NULL) == 0);
    for (i = 0; i < Threads; i++)
      CHECK(pthread_join(t[i], NULL) == 0);
    CHECK(reaped == 1 && childless == Threads - 1);
  }

  reaped = 0;
  CHECK(pthread_create(&t[0], NULL, reaps, NULL) == 0);
  for (i = 0; i < Children; i++) {
    p = vfork();
    if (!p)
      _exit(0);
    CHECK(p > 0);
  }
  CHECK(pthread_join(t[0], NULL) == 0);
  CHECK(wait(NULL) == -1 && errno == ECHILD);

  /* A signal interrupts wait() also while SIGCHLD is ignored. */
  memset(&a, 0, sizeof(a));
  a.sa_handler = count;
  CHECK(sigaction(SIGUSR1, &a, NULL) == 0);
  a.sa_handler = SIG_IGN;
  CHECK(sigaction(SIGCHLD, &a, NULL) == 0);
  CHECK(pipe(fds) == 0);
  p = fork();
  if (!p) {
    close(fds[1]);
    read(fds[0], &c, 1); /* until the parent ends */
    _exit(0);
  }
  CHECK(p > 0 && pthread_create(&t[0], NULL, waits_once, &error) == 0);
  usleep(50000);
  CHECK(pthread_kill(t[0], SIGUSR1) == 0);
  CHECK(pthread_join(t[0], NULL) == 0);
  kill(p, SIGKILL);
  CHECK(error == EINTR && handled == 1);
  CHECK(wait(NULL) == -1 && errno == ECHILD);
  return 0;
}
