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
