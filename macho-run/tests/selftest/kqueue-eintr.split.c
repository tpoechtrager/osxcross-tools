//--- kqueue-eintr.c
/* A signal that arrives while kevent waits: kevent fails with EINTR, also with SA_RESTART (Darwin does not restart
   it), with and without a timeout, from a timer, from another process and with pthread_kill from another thread. With
   THREADS=1 (environment) another thread exists the whole time, which blocks all signals. Each line is compared with
   the output on macOS 26 (kqueue-eintr.expected). */
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/event.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <TargetConditionals.h>
#if TARGET_OS_WATCH /* the watchOS SDK marks posix_spawn unavailable; the C library of the emulator has it */
extern int watch_posix_spawn(pid_t*, const char*, const posix_spawn_file_actions_t*, const posix_spawnattr_t*,
                             char* const[], char* const[]) __asm__("_posix_spawn");
#define posix_spawn watch_posix_spawn
#endif

extern char** environ;

static volatile sig_atomic_t hits;

static void on_signal(int sig) {
  (void)sig;
  hits++;
}

static void handle(int sig, int flags) {
  struct sigaction sa;
  memset(&sa, 0, sizeof sa);
  sa.sa_handler = on_signal;
  sa.sa_flags = flags;
  sigaction(sig, &sa, NULL);
}

static void timer_ms(int ms) {
  struct itimerval it = {{0, 0}, {ms / 1000, (ms % 1000) * 1000}};
  setitimer(ITIMER_REAL, &it, NULL);
}

static int wait_kq(int kq, int seconds) {
  struct kevent ev;
  struct timespec ts = {seconds, 0};
  errno = 0;
  return kevent(kq, NULL, 0, &ev, 1, seconds ? &ts : NULL);
}

static void* blocker(void* arg) {
  sigset_t all;
  (void)arg;
  sigfillset(&all);
  pthread_sigmask(SIG_BLOCK, &all, NULL);

  for (;;)
    pause();

  return NULL;
}

struct target {
  int kq;
  int n, err;
};

static void* waiter(void* arg) {
  struct target* t = arg;
  t->n = wait_kq(t->kq, 0);
  t->err = errno;
  return NULL;
}

int main(void) {
  setvbuf(stdout, NULL, _IOLBF, 0);
  const char* th = getenv("THREADS");

  if (th && *th == '1') {
    pthread_t b;
    pthread_create(&b, NULL, blocker, NULL);
  }

  int kq = kqueue(), n;

  handle(SIGALRM, 0);
  timer_ms(100);
  n = wait_kq(kq, 5);
  printf("timer, timeout: %d errno %d hits %d\n", n, errno, (int)hits);

  timer_ms(100);
  n = wait_kq(kq, 0);
  printf("timer, no timeout: %d errno %d hits %d\n", n, errno, (int)hits);

  handle(SIGALRM, SA_RESTART);
  timer_ms(100);
  n = wait_kq(kq, 5);
  printf("SA_RESTART: %d errno %d hits %d\n", n, errno, (int)hits);

  /* A signal that the kqueue also counts: the handler runs, and the event is there for the next call. */
  struct kevent ch, ev;
  struct timespec zero = {0, 0};
  EV_SET(&ch, SIGALRM, EVFILT_SIGNAL, EV_ADD, 0, 0, 0);
  kevent(kq, &ch, 1, NULL, 0, NULL);
  timer_ms(100);
  n = wait_kq(kq, 5);
  printf("counted signal: %d errno %d hits %d\n", n, errno, (int)hits);
  n = kevent(kq, NULL, 0, &ev, 1, &zero);
  printf("counted signal after: %d data %ld\n", n, n == 1 ? (long)ev.data : -1L);
  EV_SET(&ch, SIGALRM, EVFILT_SIGNAL, EV_DELETE, 0, 0, 0);
  kevent(kq, &ch, 1, NULL, 0, NULL);

  /* From another process (a host program under the emulator). */
  handle(SIGUSR1, 0);
  char cmd[64];
  snprintf(cmd, sizeof cmd, "sleep 0.1; kill -USR1 %d", (int)getpid());
  char* argv[] = {"sh", "-c", cmd, NULL};
  pid_t child;
  posix_spawn(&child, "/bin/sh", NULL, NULL, argv, environ);
  n = wait_kq(kq, 5);
  printf("kill from a child: %d errno %d hits %d\n", n, errno, (int)hits);
  waitpid(child, NULL, 0);

  /* pthread_kill to a thread that waits. */
  struct target t = {kq, 0, 0};
  pthread_t w;
  pthread_create(&w, NULL, waiter, &t);
  usleep(100000);
  pthread_kill(w, SIGUSR1);
  pthread_join(w, NULL);
  printf("pthread_kill: %d errno %d hits %d\n", t.n, t.err, (int)hits);
  return 0;
}
//--- kqueue-eintr.expected
timer, timeout: -1 errno 4 hits 1
timer, no timeout: -1 errno 4 hits 2
SA_RESTART: -1 errno 4 hits 3
counted signal: 1 errno 0 hits 4
counted signal after: 0 data -1
kill from a child: -1 errno 4 hits 5
pthread_kill: -1 errno 4 hits 6
