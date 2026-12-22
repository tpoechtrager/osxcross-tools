// SIGCHLD with SA_SIGINFO: si_code (CLD_EXITED, CLD_KILLED), si_pid, si_uid and si_status of a child that exits or is
// killed by a signal. si_status holds the Darwin number of the signal (SIGUSR1 is 30). The exit code is the number
// of the first failed check.
#include <errno.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include <TargetConditionals.h>

#if TARGET_OS_WATCH /* the watchOS SDK marks posix_spawn unavailable; the C library of the emulator has it */
extern int watch_posix_spawn(pid_t*, const char*, const posix_spawn_file_actions_t*, const posix_spawnattr_t*,
                             char* const[], char* const[]) __asm__("_posix_spawn");
#define posix_spawn watch_posix_spawn
#endif

extern char** environ;
static int n;
#define CHECK(c)                                                                  \
  do {                                                                            \
    n++;                                                                          \
    if (!(c)) {                                                                   \
      fprintf(stderr, "check %d failed, line %d, errno %d\n", n, __LINE__, errno); \
      return n;                                                                   \
    }                                                                             \
  } while (0)

static volatile int hits, code, from, uid, status;

static void handler(int sig, siginfo_t* si, void* uc) {
  (void)sig;
  (void)uc;
  hits++;
  code = si->si_code;
  from = si->si_pid;
  uid = si->si_uid;
  status = si->si_status;
}

static pid_t child(const char* script) {
  pid_t pid;
  char* args[] = {"sh", "-c", (char*)script, 0};

  return posix_spawn(&pid, "/bin/sh", 0, 0, args, environ) == 0 ? pid : -1;
}

int main(void) {
  struct sigaction sa;
  sigset_t block, none;

  memset(&sa, 0, sizeof sa);
  sa.sa_sigaction = handler;
  sa.sa_flags = SA_SIGINFO;
  CHECK(sigaction(SIGCHLD, &sa, 0) == 0);
  sigemptyset(&block);
  sigaddset(&block, SIGCHLD);
  sigemptyset(&none);

  const char* scripts[] = {"exit 7", "kill -KILL $$", "kill -USR1 $$"};
  int want_code[] = {CLD_EXITED, CLD_KILLED, CLD_KILLED};
  int want_status[] = {7, SIGKILL, SIGUSR1};

  for (int i = 0; i < 3; i++) {
    int st;
    hits = 0;
    CHECK(sigprocmask(SIG_BLOCK, &block, 0) == 0);
    pid_t pid = child(scripts[i]);
    CHECK(pid > 0);
    while (!hits)
      sigsuspend(&none);
    CHECK(code == want_code[i] && from == pid && uid == (int)getuid() && status == want_status[i]);
    CHECK(waitpid(pid, &st, 0) == pid);
    CHECK(i == 0 ? (WIFEXITED(st) && WEXITSTATUS(st) == 7) : (WIFSIGNALED(st) && WTERMSIG(st) == want_status[i]));
    CHECK(sigprocmask(SIG_UNBLOCK, &block, 0) == 0);
  }

  puts("sigchld: ok");
  return 0;
}
