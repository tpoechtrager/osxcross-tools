/* Children of fork: exit, signals, timers and the end of a child. */
//--- fork-exit.c
// A forked guest process that exits without exec (Unicorn with a time limit: the child must not wait for the
// timer thread of the parent).
#include <stdio.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
extern pid_t test_fork(void) __asm__("_fork");
int main(void) {
  int st;
  pid_t pid = test_fork();
  if (pid == 0) _exit(5);
  if (pid < 0 || waitpid(pid, &st, 0) != pid || !WIFEXITED(st) || WEXITSTATUS(st) != 5) return 1;
  puts("fork-exit: ok");
  return 0;
}
//--- fork-kill.c
// A program, its child and its grandchild, each with a second thread, compute until something ends them. The harness
// kills the three processes and checks that no process of the loader is left. With an argument the child comes from vfork,
// and the first thread of the program waits for it.
#include <pthread.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>
#include "watchos-processes.h"

static void* spin(void* arg) {
  for (volatile unsigned long i = 0;; i++) {
  }
  return arg;
}

static void print_pid(void) {
  char line[32];
  int n = snprintf(line, sizeof(line), "%d\n", (int)getpid());
  write(1, line, n);
}

int main(int argc, char** argv) {
  pthread_t t;

  if (argc > 1) {
    pthread_create(&t, NULL, spin, NULL);
    print_pid();
    if (vfork() == 0) {
      fork();
      print_pid();
      spin(NULL);
    }
    spin(NULL);
  }

  if (fork() == 0)
    fork();
  pthread_create(&t, NULL, spin, NULL);
  print_pid();
  spin(NULL);
  return 0;
}
//--- fork-timer.c
/* fork while the loader's timer thread is busy: a timer of 300 us keeps it taking the locks of the loader, and a
   child that got one of them locked hung. */
#include <signal.h>
#include <stdio.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>
#include "watchos-processes.h"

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
    if (p < 0)
      return 1;
    if (i % 8 == 7)
      while (waitpid(-1, NULL, 0) > 0) {
      }
  }
  printf("done\n");
  return 0;
}
//--- sleep-child.c
/* The parent polls for the end of a child between short sleeps, 10 s at most. The child computes for 0.3 s: with the
   virtual clock (Unicorn, green threads) the sleeps must not skip that time. */
#include <spawn.h>
#include <stdio.h>
#include <string.h>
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

int main(int argc, char** argv) {
  if (argc > 1 && !strcmp(argv[1], "child")) {
    while (clock() < 3 * CLOCKS_PER_SEC / 10)
      ;
    return 7;
  }

  char* args[] = {argv[0], "child", 0};
  pid_t pid;
  int st = 0;

  if (posix_spawn(&pid, argv[0], 0, 0, args, environ) != 0)
    return 1;

  for (int i = 0; i < 1000; i++) {
    if (waitpid(pid, &st, WNOHANG) == pid) {
      puts("reaped");
      return WIFEXITED(st) && WEXITSTATUS(st) == 7 ? 0 : 2;
    }

    usleep(10000);
  }

  puts("the child still runs after 10 s");
  return 3;
}
//--- nocldwait.c
// SA_NOCLDWAIT of a guest only concerns the children of the guest. With --native the helper is a child of the loader
// too and must stay waitable for the loader: its exit status becomes the exit code (9 here, as on macOS). A child
// that ends under SA_NOCLDWAIT leaves no status (wait4 fails with ECHILD). The exit code is the number of the first
// failed check, else 9.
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

int main(int argc, char** argv) {
  if (argc > 1 && strcmp(argv[1], "child") == 0)
    return 0;

  struct sigaction sa;
  memset(&sa, 0, sizeof sa);
  sa.sa_handler = SIG_DFL;
  sa.sa_flags = SA_NOCLDWAIT;
  CHECK(sigaction(SIGCHLD, &sa, 0) == 0);

  char* args[] = {argv[0], (char*)"child", 0};
  pid_t pid;
  CHECK(posix_spawn(&pid, argv[0], 0, 0, args, environ) == 0);
  int st;
  errno = 0;
  CHECK(waitpid(pid, &st, 0) == -1 && errno == ECHILD);
  errno = 0;
  CHECK(wait(&st) == -1 && errno == ECHILD);
  return 9;
}
//--- start-sigchld.c
/* A program whose parent ignores SIGCHLD: the signal is ignored, but the program can wait for its children. The .expected
   file is the output on macOS 27. */
#include <errno.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>

extern char** environ;

static void run(const char* what) {
  char* args[] = {(char*)"sh", (char*)"-c", (char*)"exit 3", NULL};
  int status = -1;
  pid_t pid, r;

  if (posix_spawn(&pid, "/bin/sh", NULL, NULL, args, environ)) {
    printf("%s: no child\n", what);
    return;
  }

  r = waitpid(pid, &status, 0);
  printf("%s: %s, status %d\n", what, r == pid ? "found" : strerror(errno), status);
}

int main(void) {
  struct sigaction sa;

  sigaction(SIGCHLD, NULL, &sa);
  printf("SIGCHLD %s\n", sa.sa_handler == SIG_IGN ? "ignored" : "not ignored");
  run("at the start");
  signal(SIGCHLD, SIG_IGN);
  run("ignored by the program");
  return 0;
}
//--- start-sigchld.expected
SIGCHLD ignored
at the start: found, status 768
ignored by the program: No child processes, status -1
