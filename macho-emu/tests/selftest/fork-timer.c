/* fork while the loader's timer thread is busy: a timer of 300 us keeps it taking the locks of the loader, and a
   child that got one of them locked hung. 32-bit programs cannot fork with --native. */
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>

static void handler(int sig) {
  (void)sig;
}

int main(void) {
  struct itimerval it = {{0, 300}, {0, 300}};
  signal(SIGCHLD, handler);
  signal(SIGINT, handler);
  signal(SIGALRM, handler);
  setitimer(ITIMER_REAL, &it, NULL);

  for (int i = 0; i < 1000; i++) {
    pid_t p = fork();
    if (p == 0) {
      signal(SIGINT, SIG_DFL);
      signal(SIGCHLD, SIG_DFL);
      _exit(0);
    }
    if (p < 0) {
      if (errno == ENOTSUP)
        break;
      return 1;
    }
    if (i % 8 == 7)
      while (waitpid(-1, NULL, 0) > 0) {
      }
  }
  printf("done\n");
  return 0;
}
