// Descriptor inheritance across posix_spawn and execve, as on Darwin: a descriptor without FD_CLOEXEC reaches the
// child, one with it does not; POSIX_SPAWN_CLOEXEC_DEFAULT passes only the descriptors that the file actions name.
// The children are this program (a Mach-O file, run by a new loader) and /bin/sh (a host program).
// The exit code is the number of the first failed check.
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include "watchos-processes.h"
// Declared here: the iOS 4.2 SDK has no spawn.h, and the watchOS SDKs mark the functions unavailable.
typedef void* posix_spawn_file_actions_t;
int posix_spawn(int*, const char*, const posix_spawn_file_actions_t*, void* const*, char* const[], char* const[]);
int posix_spawn_file_actions_init(posix_spawn_file_actions_t*);
int posix_spawn_file_actions_destroy(posix_spawn_file_actions_t*);
int posix_spawn_file_actions_adddup2(posix_spawn_file_actions_t*, int, int);
int posix_spawn_file_actions_addinherit_np(posix_spawn_file_actions_t*, int);
int posix_spawnattr_init(void**);
int posix_spawnattr_destroy(void**);
int posix_spawnattr_setflags(void**, short);
#define CLOEXEC_DEFAULT 0x4000
extern char** environ;

static int n;
#define CHECK(c)                                                                                   \
  do {                                                                                             \
    n++;                                                                                           \
    if (!(c)) {                                                                                    \
      fprintf(stderr, "proc-fds: check %d failed (line %d)\n", n, __LINE__);                       \
      return n;                                                                                    \
    }                                                                                              \
  } while (0)

// Child: for each descriptor of argv, "o" if it is open and writable, "c" if it is closed. An open one also gets
// a byte, so the parent sees that it is the same pipe.
static int child(int argc, char** argv) {
  char out[64];
  int k = 0;

  for (int i = 2; i < argc && k < 60; i++) {
    int fd = atoi(argv[i]);
    out[k++] = fcntl(fd, F_GETFD) < 0 ? 'c' : write(fd, "!", 1) == 1 ? 'o' : '?';
  }

  out[k++] = '\n';
  write(1, out, k);
  return 0;
}

// Runs prog with argv, its stdout on a pipe; returns what it printed and its exit status.
static int run(const char* prog, char** argv, posix_spawn_file_actions_t* fa, void** attr, char* buf, int size,
               int* status) {
  int o[2], k = 0, r;
  pid_t pid;
  posix_spawn_file_actions_t own;

  if (pipe(o) || fcntl(o[0], F_SETFD, FD_CLOEXEC) || fcntl(o[1], F_SETFD, FD_CLOEXEC))
    return -1;

  if (!fa) {
    posix_spawn_file_actions_init(&own);
    fa = &own;
  }

  posix_spawn_file_actions_adddup2(fa, o[1], 1);
  r = posix_spawn(&pid, prog, fa, attr, argv, environ);

  if (fa == &own)
    posix_spawn_file_actions_destroy(&own);
  close(o[1]);

  if (r) {
    close(o[0]);
    return -1;
  }

  while (k < size - 1 && (r = read(o[0], buf + k, size - 1 - k)) > 0)
    k += r;

  buf[k] = 0;
  close(o[0]);
  return waitpid(pid, status, 0) == pid ? 0 : -1;
}

static int drained(int fd, int want) { // reads what the children wrote into a pipe
  char b[16];
  int r = read(fd, b, sizeof(b));
  return r == want;
}

int main(int argc, char** argv) {
  if (argc > 1 && !strcmp(argv[1], "child"))
    return child(argc, argv);

  if (argc > 1 && !strcmp(argv[1], "exec")) { // the exec path: a host shell writes to the descriptor
    char* sh[] = {"sh", "-c", argv[2], 0};
    execve("/bin/sh", sh, environ);
    return 99;
  }

  char buf[256], a[16], b[16], cmd[128];
  int keep[2], drop[2], st;

  // Descriptors from pipe and open have no FD_CLOEXEC; O_CLOEXEC and F_SETFD set it.
  CHECK(pipe(keep) == 0 && pipe(drop) == 0);
  CHECK(fcntl(keep[1], F_GETFD) == 0 && fcntl(drop[1], F_GETFD) == 0);
  CHECK(fcntl(drop[1], F_SETFD, FD_CLOEXEC) == 0 && fcntl(drop[1], F_GETFD) == FD_CLOEXEC);
  int ro = open("/dev/null", O_RDONLY | O_CLOEXEC);
  CHECK(ro > 2 && fcntl(ro, F_GETFD) == FD_CLOEXEC);
  int d = dup(keep[1]);
  CHECK(d > 2 && fcntl(d, F_GETFD) == 0);
  int dc = fcntl(keep[1], F_DUPFD_CLOEXEC, 20);
  CHECK(dc >= 20 && fcntl(dc, F_GETFD) == FD_CLOEXEC);
  CHECK(fcntl(77, F_GETFD) == -1 && errno == EBADF);
  close(d);
  close(dc);
  close(ro);

  // A Mach-O child (a new loader) sees keep[1] and not drop[1].
  sprintf(a, "%d", keep[1]);
  sprintf(b, "%d", drop[1]);
  char* self[] = {argv[0], "child", a, b, 0};
  CHECK(run(argv[0], self, 0, 0, buf, sizeof(buf), &st) == 0 && WIFEXITED(st) && WEXITSTATUS(st) == 0);
  CHECK(!strcmp(buf, "oc\n"));
  CHECK(drained(keep[0], 1));

  // A host program: the same.
  sprintf(cmd, "printf x >&%d && echo ok; { printf x >&%d; } 2>/dev/null || echo closed", keep[1], drop[1]);
  char* sh[] = {"sh", "-c", cmd, 0};
  CHECK(run("/bin/sh", sh, 0, 0, buf, sizeof(buf), &st) == 0 && WIFEXITED(st) && WEXITSTATUS(st) == 0);
  CHECK(!strcmp(buf, "ok\nclosed\n"));
  CHECK(drained(keep[0], 1));

  // F_SETFD 0 takes the flag back.
  CHECK(fcntl(drop[1], F_SETFD, 0) == 0);
  CHECK(run(argv[0], self, 0, 0, buf, sizeof(buf), &st) == 0 && !strcmp(buf, "oo\n"));
  CHECK(drained(keep[0], 1) && drained(drop[0], 1));
  CHECK(fcntl(drop[1], F_SETFD, FD_CLOEXEC) == 0);

  // POSIX_SPAWN_CLOEXEC_DEFAULT: only the descriptors of the file actions, here drop[1] by addinherit_np.
  void* attr;
  posix_spawn_file_actions_t fa;
  CHECK(posix_spawnattr_init(&attr) == 0 && posix_spawnattr_setflags(&attr, CLOEXEC_DEFAULT) == 0);
  CHECK(posix_spawn_file_actions_init(&fa) == 0 && posix_spawn_file_actions_addinherit_np(&fa, drop[1]) == 0);
  CHECK(run(argv[0], self, &fa, &attr, buf, sizeof(buf), &st) == 0 && !strcmp(buf, "co\n"));
  CHECK(drained(drop[0], 1));
  posix_spawn_file_actions_destroy(&fa);
  CHECK(posix_spawn_file_actions_init(&fa) == 0 && posix_spawn_file_actions_addinherit_np(&fa, drop[1]) == 0);
  CHECK(run("/bin/sh", sh, &fa, &attr, buf, sizeof(buf), &st) == 0 && !strcmp(buf, "")); // keep[1] is closed
  CHECK(drained(drop[0], 1));
  posix_spawn_file_actions_destroy(&fa);
  posix_spawnattr_destroy(&attr);

  // execve: a spawned copy of this program replaces itself with sh, which inherits keep[1] only.
  char* ex[] = {argv[0], "exec", cmd, 0};
  CHECK(run(argv[0], ex, 0, 0, buf, sizeof(buf), &st) == 0 && WIFEXITED(st) && WEXITSTATUS(st) == 0);
  CHECK(!strcmp(buf, "ok\nclosed\n"));
  CHECK(drained(keep[0], 1));

  // The parent's ends are not affected by the spawns.
  CHECK(fcntl(keep[1], F_GETFD) == 0 && fcntl(drop[1], F_GETFD) == FD_CLOEXEC);
  CHECK(write(keep[1], "z", 1) == 1 && drained(keep[0], 1));
  puts("proc-fds: ok");
  return 0;
}
