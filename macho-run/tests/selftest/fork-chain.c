// A signal of the host reaches a child of fork that waits for it, and the child of that child, when the parent took
// signals before the fork.
#include <signal.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>

static volatile sig_atomic_t got;

static void handler(int sig) { got = sig; }

// A child of this process that takes SIGUSR1 while it waits, 'depth' times in a row. Returns 0 when all did.
static int run(int depth) {
  int ready[2];
  if (pipe(ready))
    return 2;
  pid_t child = fork();
  if (child < 0)
    return 2;
  if (child) // the read below ends when the child does
    close(ready[1]);
  if (!child) {
    sigset_t block, none;
    sigemptyset(&none);
    sigemptyset(&block);
    sigaddset(&block, SIGUSR1);
    sigprocmask(SIG_BLOCK, &block, 0);
    got = 0;
    alarm(20);
    if (write(ready[1], "x", 1) != 1)
      _exit(2);
    while (!got)
      sigsuspend(&none);
    sigprocmask(SIG_UNBLOCK, &block, 0);
    alarm(0);
    if (got != SIGUSR1)
      _exit(1);
    _exit(depth > 1 ? run(depth - 1) : 0);
  }
  char c;
  int status;
  if (read(ready[0], &c, 1) != 1 || kill(child, SIGUSR1) || waitpid(child, &status, 0) != child)
    return 2;
  close(ready[0]);
  return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
}

int main(void) {
  signal(SIGUSR1, handler);
  signal(SIGALRM, handler);
  sigset_t block, old;
  sigemptyset(&block);
  sigaddset(&block, SIGALRM);
  sigprocmask(SIG_BLOCK, &block, &old);
  alarm(1);
  sigsuspend(&old); // the loader now has its timer thread
  sigprocmask(SIG_SETMASK, &old, 0);
  int r = run(2);
  printf("fork-chain: %d\n", r);
  return r;
}
