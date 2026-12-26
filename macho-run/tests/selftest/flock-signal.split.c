//--- flock-signal.c
/* A signal ends the wait for a file lock in flock() and open(O_EXLOCK), or the wait restarts with SA_RESTART. The
   output is that of macOS 26. */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/file.h>
#include <unistd.h>

static volatile sig_atomic_t alarms;
static int holder;

static void handler(int sig) {
  (void)sig;
  if (++alarms == 2)
    flock(holder, LOCK_UN);
}

static void arm(int flags) {
  struct sigaction sa;
  memset(&sa, 0, sizeof sa);
  sa.sa_handler = handler;
  sa.sa_flags = flags;
  sigaction(SIGALRM, &sa, 0);
  alarms = 0;
}

int main(int argc, char** argv) {
  char path[1024];
  snprintf(path, sizeof path, "%s.lock", argv[0]);
  holder = open(path, O_CREAT | O_RDWR | O_EXLOCK, 0600);
  int other = open(path, O_RDWR);
  if (holder < 0 || other < 0)
    return 1;

  arm(0);
  alarm(1);
  errno = 0;
  int r = flock(other, LOCK_EX);
  printf("flock: %d %d alarms %d\n", r, errno, alarms);
  alarm(1);
  alarms = 0;
  errno = 0;
  r = open(path, O_RDWR | O_EXLOCK);
  printf("open: %d %d alarms %d\n", r, errno, alarms);

  /* The second alarm releases the lock, so the restarted wait succeeds. */
  arm(SA_RESTART);
  struct sigaction sa;
  sigaction(SIGALRM, 0, &sa);
  alarms = 1;
  alarm(1);
  errno = 0;
  r = open(path, O_RDWR | O_EXLOCK);
  printf("restarted open: %d %d alarms %d\n", r >= 0, errno, alarms);
  if (r >= 0)
    close(r);
  flock(holder, LOCK_EX);
  alarms = 1;
  alarm(1);
  errno = 0;
  r = flock(other, LOCK_EX);
  printf("restarted flock: %d %d alarms %d\n", r, errno, alarms);
  unlink(path);
  return 0;
}
//--- flock-signal.expected
flock: -1 4 alarms 1
open: -1 4 alarms 1
restarted open: 1 0 alarms 2
restarted flock: 0 0 alarms 2
