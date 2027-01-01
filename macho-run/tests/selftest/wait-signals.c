// A wait for a child that has ended reports it, also when a signal of a timer arrives while the call starts: the signal
// ends only a call that has to wait, as on macOS. Neither SA_RESTART nor a retry of the program hides an EINTR here.
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>
#include "watchos-processes.h"

static volatile sig_atomic_t alarms;

static void handler(int sig) {
  (void)sig;
  alarms++;
}

static double now(void) {
  struct timeval tv;

  gettimeofday(&tv, NULL);
  return tv.tv_sec + tv.tv_usec / 1e6;
}

int main(void) {
  struct sigaction sa;
  struct itimerval fast = {{0, 200}, {0, 200}}, off = {{0, 0}, {0, 0}};
  siginfo_t info;

  memset(&sa, 0, sizeof sa);
  sa.sa_handler = handler;
  sigaction(SIGALRM, &sa, NULL);

  const pid_t pid = fork();

  if (pid == 0)
    _exit(7);

  if (waitid(P_PID, pid, &info, WEXITED | WNOWAIT) || info.si_pid != pid)
    return 1;

  setitimer(ITIMER_REAL, &fast, NULL);

  // the child stays: WNOWAIT leaves it
  const double end = now() + 2;
  int calls = 0, failed = 0;

  while (calls < 200000 && (alarms < 2000 || calls < 2000) && now() < end) {
    calls++;

    if (waitid(P_PID, pid, &info, WEXITED | WNOWAIT) || info.si_pid != pid)
      failed += errno == EINTR ? 1 : 1000000;
  }

  setitimer(ITIMER_REAL, &off, NULL);

  int st = 0;

  if (failed || !alarms || waitpid(pid, &st, 0) != pid || !WIFEXITED(st) || WEXITSTATUS(st) != 7) {
    printf("wait-signals: %d of %d calls failed, %d signals\n", failed, calls, (int)alarms);
    return 2;
  }

  puts("wait-signals: ok");
  return 0;
}
