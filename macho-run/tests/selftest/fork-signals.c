/* Signals and fork: the child inherits the handlers and the mask, but no pending signal and no timer; signals and stops
   reach a child that computes; a child outlives its parent. The exit code is the number of the first check that fails. */
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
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

static volatile sig_atomic_t alarms, users, others;
static volatile unsigned long spin;

static void handler(int sig) {
  if (sig == SIGALRM)
    alarms++;
  else if (sig == SIGUSR1)
    users++;
  else
    others++;
}

static void ms(int t) {
  struct timespec ts = {t / 1000, (t % 1000) * 1000000L};
  while (nanosleep(&ts, &ts) && errno == EINTR) {
  }
}

static pid_t spinner(void) { /* a child that only computes */
  int p[2];
  char c;

  if (pipe(p))
    return -1;
  pid_t pid = fork();
  if (pid == 0) {
    write(p[1], "x", 1);
    for (;;)
      spin++;
  }
  close(p[1]);
  read(p[0], &c, 1);
  close(p[0]);
  return pid;
}

static volatile int leave;

/* a thread that does not block SIGTERM */
static void *unblocked(void *arg) {
  while (!leave)
    ms(1);
  return arg;
}

static int child(void) {
  sigset_t set;
  struct sigaction sa;
  struct itimerval it;

  CHECK(sigpending(&set) == 0 && !sigismember(&set, SIGUSR1));
  CHECK(sigprocmask(SIG_SETMASK, NULL, &set) == 0 && sigismember(&set, SIGUSR1) && !sigismember(&set, SIGUSR2));
  CHECK(sigaction(SIGUSR1, NULL, &sa) == 0 && sa.sa_handler == handler);
  CHECK(sigaction(SIGUSR2, NULL, &sa) == 0 && sa.sa_handler == SIG_IGN);
  CHECK(getitimer(ITIMER_REAL, &it) == 0 && it.it_value.tv_sec == 0 && it.it_value.tv_usec == 0);
  sigemptyset(&set);
  sigprocmask(SIG_SETMASK, &set, NULL);
  ms(20);
  CHECK(users == 0);
  CHECK(raise(SIGUSR1) == 0 && users == 1);
  it.it_value.tv_usec = 1000; /* its own timer */
  it.it_interval.tv_usec = 0;
  alarms = 0;
  CHECK(setitimer(ITIMER_REAL, &it, NULL) == 0);
  for (int i = 0; i < 2000 && !alarms; i++)
    ms(1);
  CHECK(alarms == 1);
  return 50;
}

int main(void) {
  sigset_t set, none;
  struct itimerval it = {{0, 0}, {100, 0}};
  int st, p[2];
  pid_t pid;

  signal(SIGALRM, handler);
  signal(SIGUSR1, handler);
  signal(SIGUSR2, SIG_IGN);
  sigemptyset(&none);
  sigemptyset(&set);
  sigaddset(&set, SIGUSR1);
  CHECK(sigprocmask(SIG_BLOCK, &set, NULL) == 0 && raise(SIGUSR1) == 0);
  CHECK(setitimer(ITIMER_REAL, &it, NULL) == 0);
  pid = fork();
  if (pid == 0)
    _exit(child());
  CHECK(pid > 0 && waitpid(pid, &st, 0) == pid);
  CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 50);
  CHECK(sigpending(&set) == 0 && sigismember(&set, SIGUSR1)); /* still pending here */
  CHECK(getitimer(ITIMER_REAL, &it) == 0 && it.it_value.tv_sec > 50);
  memset(&it, 0, sizeof(it));
  CHECK(setitimer(ITIMER_REAL, &it, NULL) == 0 && sigprocmask(SIG_SETMASK, &none, NULL) == 0 && users == 1);

  /* The way a child ends. */
  pid = fork();
  if (pid == 0)
    abort();
  CHECK(waitpid(pid, &st, 0) == pid && WIFSIGNALED(st) && WTERMSIG(st) == SIGABRT);
  pid = fork();
  if (pid == 0) {
    *(volatile int*)8 = 1;
    _exit(1);
  }
  /* macho-run reports the fault and ends with an exit status of its own instead of the signal. */
  CHECK(waitpid(pid, &st, 0) == pid && (WIFSIGNALED(st) || WEXITSTATUS(st) > 1));

  /* Signals to a child that computes: a stop, a continue, the end. */
  int sigs[] = {SIGTERM, SIGKILL};
  for (int i = 0; i < 2; i++) {
    pid = spinner();
    CHECK(pid > 0 && kill(pid, SIGSTOP) == 0);
    CHECK(waitpid(pid, &st, WUNTRACED) == pid && WIFSTOPPED(st) && WSTOPSIG(st) == SIGSTOP);
    CHECK(kill(pid, SIGCONT) == 0);
    ms(5);
    CHECK(waitpid(pid, &st, WNOHANG) == 0 && kill(pid, sigs[i]) == 0);
    CHECK(waitpid(pid, &st, 0) == pid && WIFSIGNALED(st) && WTERMSIG(st) == sigs[i]);
  }

  /* A process group of children. */
  pid = spinner();
  CHECK(pid > 0 && setpgid(pid, pid) == 0 && getpgid(pid) == pid && getpgid(0) != pid);
  CHECK(kill(-pid, SIGTERM) == 0 && waitpid(-pid, &st, 0) == pid && WIFSIGNALED(st) && WTERMSIG(st) == SIGTERM);

  /* Signals arrive during the forks, and none is lost for good. */
  struct itimerval fast = {{0, 500}, {0, 500}};
  alarms = 0;
  signal(SIGCHLD, handler);
  CHECK(setitimer(ITIMER_REAL, &fast, NULL) == 0);
  for (int i = 0; i < 40; i++) {
    pid = fork();
    if (pid == 0)
      _exit(i);
    CHECK(pid > 0);
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {
    }
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == i);
  }
  CHECK(setitimer(ITIMER_REAL, &it, NULL) == 0 && alarms > 0 && others > 0);
  signal(SIGCHLD, SIG_DFL);

  /* The parent of a process ends, the process goes on, also when it computes. */
  CHECK(pipe(p) == 0);
  pid = fork();
  if (pid == 0) {
    pid_t middle = getpid();
    if (fork() == 0) {
      close(p[0]);
      while (getppid() == middle)
        spin++;
      ms(20);
      pid_t again = fork();
      if (again == 0) {
        write(p[1], "a", 1);
        _exit(0);
      }
      waitpid(again, NULL, 0);
      write(p[1], "b", 1);
      _exit(0);
    }
    _exit(9);
  }
  close(p[1]);
  CHECK(waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 9);
  char c[2] = "";
  CHECK(read(p[0], c, 1) == 1 && read(p[0], c + 1, 1) == 1 && c[0] == 'a' && c[1] == 'b');
  CHECK(read(p[0], c, 1) == 0);
  CHECK(waitpid(-1, &st, 0) == -1 && errno == ECHILD);

  /* A signal for a child whose only thread blocks it waits, although another thread of the parent does not. */
  pthread_t t;
  CHECK(pthread_create(&t, NULL, unblocked, NULL) == 0);
  sigemptyset(&set);
  sigaddset(&set, SIGTERM);
  CHECK(pthread_sigmask(SIG_BLOCK, &set, NULL) == 0);
  for (int i = 0; i < 20; i++) {
    pid = fork();
    if (pid == 0) {
      sigset_t pending;
      for (int k = 0; k < 2000 && sigpending(&pending) == 0 && !sigismember(&pending, SIGTERM); k++)
        ms(1);
      _exit(sigismember(&pending, SIGTERM) ? 0 : 1);
    }
    CHECK(pid > 0 && kill(pid, SIGTERM) == 0);
    CHECK(waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0);
  }
  leave = 1;
  CHECK(pthread_join(t, NULL) == 0 && pthread_sigmask(SIG_UNBLOCK, &set, NULL) == 0);

  /* vfork, as programs use it, and the functions on top of fork. */
  pid = vfork();
  if (pid == 0)
    _exit(12);
  CHECK(pid > 0 && waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 12);
  puts("fork-signals: ok");
  return 0;
}
