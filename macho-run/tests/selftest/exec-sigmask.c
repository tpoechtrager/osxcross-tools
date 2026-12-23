// The signals that are blocked stay blocked in the program that execv starts. The exit code is the number of the
// first check that fails.
#include <signal.h>
#include <string.h>
#include <unistd.h>

static int n;
#define CHECK(c) do { n++; if (!(c)) return n; } while (0)

int main(int argc, char** argv) {
  sigset_t set;

  if (argc < 2 || strcmp(argv[1], "again")) {
    sigemptyset(&set);
    sigaddset(&set, SIGALRM);
    sigaddset(&set, SIGUSR1);
    CHECK(sigprocmask(SIG_SETMASK, &set, 0) == 0);
    char* args[] = {argv[0], "again", 0};
    execv(argv[0], args);
    return 100;
  }

  CHECK(sigprocmask(SIG_BLOCK, 0, &set) == 0);
  CHECK(sigismember(&set, SIGALRM) == 1 && sigismember(&set, SIGUSR1) == 1 && sigismember(&set, SIGUSR2) == 0);
  CHECK(raise(SIGUSR1) == 0);
  sigset_t pending;
  CHECK(sigpending(&pending) == 0 && sigismember(&pending, SIGUSR1) == 1);
  return 0;
}
