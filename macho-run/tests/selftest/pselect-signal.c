/* pselect sets its signal mask and waits in one step: a signal that is pending when the call starts ends it at once,
   also one of a child that has ended before, and the old mask is back afterwards. */
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <sys/select.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(c)                                                                                   \
  do {                                                                                             \
    if (!(c)) {                                                                                    \
      fprintf(stderr, "pselect-signal: line %d failed, errno %d\n", __LINE__, errno);              \
      return 1;                                                                                    \
    }                                                                                              \
  } while (0)

static volatile sig_atomic_t got;
static void handler(int s) { got++; }

static pthread_t waiter;

static void* sender(void* arg) {
  usleep(20000);
  pthread_kill(waiter, SIGUSR1);
  return 0;
}

int main(void) {
  struct sigaction sa = {0};
  sigset_t block, waiting, now;
  int p[2];
  fd_set rd;
  struct timespec forever = {10, 0}, none = {0, 0}, shortly = {0, 20000000};

  alarm(30);
  sa.sa_handler = handler;
  sa.sa_flags = SA_RESTART;
  sigaction(SIGUSR1, &sa, 0);
  sigaction(SIGCHLD, &sa, 0);
  sigemptyset(&block);
  sigaddset(&block, SIGUSR1);
  sigaddset(&block, SIGCHLD);
  sigprocmask(SIG_BLOCK, &block, 0);
  sigemptyset(&waiting);
  CHECK(pipe(p) == 0);
  waiter = pthread_self();

  for (int i = 0; i < 50; i++) {
    got = 0;
    CHECK(kill(getpid(), SIGUSR1) == 0 && got == 0);
    FD_ZERO(&rd);
    FD_SET(p[0], &rd);
    CHECK(pselect(p[0] + 1, &rd, 0, 0, i % 2 ? &forever : 0, &waiting) == -1 && errno == EINTR);
    CHECK(got == 1);
    sigprocmask(SIG_SETMASK, 0, &now);
    CHECK(sigismember(&now, SIGUSR1) == 1);
  }

  /* A child that ended before the call. */
  for (int i = 0; i < 20; i++) {
    got = 0;
    pid_t pid = fork();

    if (!pid)
      _exit(0);

    CHECK(pid > 0);
    int st;
    CHECK(waitpid(pid, &st, 0) == pid);
    CHECK(pselect(0, 0, 0, 0, &forever, &waiting) == -1 && errno == EINTR && got >= 1);
  }

  /* No signal: the timeout, and the mask is restored. */
  got = 0;
  CHECK(pselect(0, 0, 0, 0, &shortly, &waiting) == 0);
  sigprocmask(SIG_SETMASK, 0, &now);
  CHECK(sigismember(&now, SIGUSR1) == 1);
  CHECK(kill(getpid(), SIGUSR1) == 0 && got == 0);

  /* The mask blocks the pending signal: the timeout. */
  CHECK(pselect(0, 0, 0, 0, &none, &block) == 0 && got == 0);
  CHECK(pselect(0, 0, 0, 0, &forever, &waiting) == -1 && errno == EINTR && got == 1);

  /* A ready descriptor goes first: the signal stays pending. */
  got = 0;
  CHECK(write(p[1], "x", 1) == 1 && kill(getpid(), SIGUSR1) == 0);
  FD_ZERO(&rd);
  FD_SET(p[0], &rd);
  CHECK(pselect(p[0] + 1, &rd, 0, 0, &forever, &waiting) == 1 && got == 0);
  sigset_t pending;
  CHECK(sigpending(&pending) == 0 && sigismember(&pending, SIGUSR1) == 1);
  char c;
  CHECK(read(p[0], &c, 1) == 1);
  CHECK(pselect(0, 0, 0, 0, &forever, &waiting) == -1 && errno == EINTR && got == 1);

  /* A signal while the thread waits, with another thread alive. */
  for (int i = 0; i < 10; i++) {
    pthread_t t;
    got = 0;
    CHECK(pthread_create(&t, 0, sender, 0) == 0);
    CHECK(pselect(0, 0, 0, 0, &forever, &waiting) == -1 && errno == EINTR && got == 1);
    CHECK(pthread_join(t, 0) == 0);
  }

  puts("ok");
  return 0;
}
