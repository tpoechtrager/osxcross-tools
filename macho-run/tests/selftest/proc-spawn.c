// posix_spawn file actions and attributes, posix_spawnp, the errors of posix_spawn, and system, as on Darwin.
// The children are /bin/sh and this program (a Mach-O file, run by a new loader).
// The exit code is the number of the first failed check.
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
// Declared here: the iOS 4.2 SDK has no spawn.h, and the iOS SDKs mark the chdir actions unavailable.
typedef void* posix_spawn_file_actions_t;
int posix_spawn(int*, const char*, const posix_spawn_file_actions_t*, void* const*, char* const[], char* const[]);
int posix_spawnp(int*, const char*, const posix_spawn_file_actions_t*, void* const*, char* const[], char* const[]);
int posix_spawn_file_actions_init(posix_spawn_file_actions_t*);
int posix_spawn_file_actions_destroy(posix_spawn_file_actions_t*);
int posix_spawn_file_actions_adddup2(posix_spawn_file_actions_t*, int, int);
int posix_spawn_file_actions_addclose(posix_spawn_file_actions_t*, int);
int posix_spawn_file_actions_addopen(posix_spawn_file_actions_t*, int, const char*, int, mode_t);
int posix_spawn_file_actions_addchdir_np(posix_spawn_file_actions_t*, const char*);
int posix_spawn_file_actions_addfchdir_np(posix_spawn_file_actions_t*, int);
int posix_spawnattr_init(void**);
int posix_spawnattr_destroy(void**);
int posix_spawnattr_setflags(void**, short);
int posix_spawnattr_setpgroup(void**, pid_t);
int posix_spawnattr_setsigmask(void**, const sigset_t*);
int posix_spawnattr_setsigdefault(void**, const sigset_t*);
int test_system(const char*) __asm__("_system"); // unavailable on iOS
#define SETPGROUP 0x2
#define SETSIGDEF 0x4
#define SETSIGMASK 0x8
#define SETEXEC 0x40
#define START_SUSPENDED 0x80
#define SETSID 0x400
extern char** environ;

static volatile sig_atomic_t sigpipes;

static void count(int signal) {
  (void)signal;
  sigpipes++;
}

static int n;
#define CHECK(c)                                                                                   \
  do {                                                                                             \
    n++;                                                                                           \
    if (!(c)) {                                                                                    \
      fprintf(stderr, "proc-spawn: check %d failed (line %d)\n", n, __LINE__);                     \
      return n;                                                                                    \
    }                                                                                              \
  } while (0)

// Runs prog with argv, its stdout on a pipe; returns what it printed and its exit status (-1: posix_spawn
// failed, errno has its result).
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
    errno = r;
    return -1;
  }

  while (k < size - 1 && (r = read(o[0], buf + k, size - 1 - k)) > 0)
    k += r;

  buf[k] = 0;
  close(o[0]);
  return waitpid(pid, status, 0) == pid ? 0 : -1;
}

static int sh(const char* cmd, posix_spawn_file_actions_t* fa, void** attr, char* buf, int size, int* status) {
  char* argv[] = {"sh", "-c", (char*)cmd, 0};
  return run("/bin/sh", argv, fa, attr, buf, size, status);
}

static int attr_flags(void** attr, short flags) {
  return posix_spawnattr_init(attr) || posix_spawnattr_setflags(attr, flags);
}

int main(int argc, char** argv) {
  if (argc > 1 && !strcmp(argv[1], "ids")) { // child: group and session leader?
    printf("%s %s\n", getpgrp() == getpid() ? "leader" : "member", getsid(0) == getpid() ? "session" : "-");
    return 0;
  }

  if (argc > 1 && !strcmp(argv[1], "setexec")) { // child: becomes sh, with a file on descriptor 5
    posix_spawn_file_actions_t fa;
    void* attr;
    pid_t pid;
    char* args[] = {"sh", "-c", "echo replaced >&5; exit 42", 0};

    if (posix_spawn_file_actions_init(&fa) ||
        posix_spawn_file_actions_addopen(&fa, 5, argv[2], O_WRONLY | O_CREAT | O_TRUNC, 0600) ||
        attr_flags(&attr, SETEXEC))
      return 98;
    int e = posix_spawn(&pid, "/bin/sh", &fa, &attr, args, environ);
    printf("returned %d\n", e);
    return 99;
  }

  char buf[256], cmd[128];
  int st, fd;
  posix_spawn_file_actions_t fa;
  void* attr;
  char file[1024];
  snprintf(file, sizeof(file), "%s.tmp", argv[0]);

  // addopen, addclose, adddup2
  CHECK(posix_spawn_file_actions_init(&fa) == 0);
  CHECK(posix_spawn_file_actions_addopen(&fa, 5, file, O_WRONLY | O_CREAT | O_TRUNC, 0600) == 0);
  CHECK(sh("echo opened >&5", &fa, 0, buf, sizeof(buf), &st) == 0 && WIFEXITED(st) && WEXITSTATUS(st) == 0);
  posix_spawn_file_actions_destroy(&fa);
  fd = open(file, O_RDONLY);
  CHECK(fd >= 0 && read(fd, buf, sizeof(buf)) == 7 && !memcmp(buf, "opened\n", 7));
  close(fd);
  int p[2];
  CHECK(pipe(p) == 0);
  sprintf(cmd, "{ printf x >&%d; } 2>/dev/null && echo open || echo closed", p[1]);
  CHECK(sh(cmd, 0, 0, buf, sizeof(buf), &st) == 0 && !strcmp(buf, "open\n"));
  CHECK(read(p[0], buf, 1) == 1);
  CHECK(posix_spawn_file_actions_init(&fa) == 0 && posix_spawn_file_actions_addclose(&fa, p[1]) == 0);
  CHECK(sh(cmd, &fa, 0, buf, sizeof(buf), &st) == 0 && !strcmp(buf, "closed\n"));
  posix_spawn_file_actions_destroy(&fa);
  close(p[0]);
  close(p[1]);

  // addchdir_np, addfchdir_np; the caller's directory stays.
  char here[1024];
  CHECK(getcwd(here, sizeof(here)) != 0);
  CHECK(posix_spawn_file_actions_init(&fa) == 0 && posix_spawn_file_actions_addchdir_np(&fa, "/") == 0);
  CHECK(sh("pwd", &fa, 0, buf, sizeof(buf), &st) == 0 && !strcmp(buf, "/\n"));
  posix_spawn_file_actions_destroy(&fa);
  fd = open("/usr", O_RDONLY);
  CHECK(fd >= 0 && posix_spawn_file_actions_init(&fa) == 0 && posix_spawn_file_actions_addfchdir_np(&fa, fd) == 0);
  CHECK(sh("pwd", &fa, 0, buf, sizeof(buf), &st) == 0 && !strcmp(buf, "/usr\n"));
  posix_spawn_file_actions_destroy(&fa);
  close(fd);
  CHECK(getcwd(buf, sizeof(buf)) != 0 && !strcmp(buf, here));

  // A failing file action is the error of posix_spawn.
  CHECK(posix_spawn_file_actions_init(&fa) == 0);
  CHECK(posix_spawn_file_actions_addopen(&fa, 5, "/no/such/dir/x", O_RDONLY, 0) == 0);
  CHECK(sh("exit 0", &fa, 0, buf, sizeof(buf), &st) == -1 && errno == ENOENT);
  posix_spawn_file_actions_destroy(&fa);

  // POSIX_SPAWN_SETPGROUP and POSIX_SPAWN_SETSID (the Mach-O child reports).
  char* ids[] = {argv[0], "ids", 0};
  CHECK(run(argv[0], ids, 0, 0, buf, sizeof(buf), &st) == 0 && !strcmp(buf, "member -\n"));
  CHECK(attr_flags(&attr, SETPGROUP) == 0 && posix_spawnattr_setpgroup(&attr, 0) == 0);
  CHECK(run(argv[0], ids, 0, &attr, buf, sizeof(buf), &st) == 0 && !strcmp(buf, "leader -\n"));
  posix_spawnattr_destroy(&attr);
  CHECK(attr_flags(&attr, SETSID) == 0);
  CHECK(run(argv[0], ids, 0, &attr, buf, sizeof(buf), &st) == 0 && !strcmp(buf, "leader session\n"));
  posix_spawnattr_destroy(&attr);

  // Signals: a host child gets SIGPIPE with the default action unless the caller ignores it (the loader itself
  // ignores it), the mask of POSIX_SPAWN_SETSIGMASK, and the defaults of POSIX_SPAWN_SETSIGDEF. The status
  // has Darwin's numbers (SIGUSR1 30).
  CHECK(sh("kill -PIPE $$; echo alive", 0, 0, buf, sizeof(buf), &st) == 0);
  CHECK(WIFSIGNALED(st) && WTERMSIG(st) == SIGPIPE && !*buf);
  struct sigaction ign, old;
  memset(&ign, 0, sizeof(ign));
  ign.sa_handler = SIG_IGN;
  CHECK(sigaction(SIGPIPE, &ign, &old) == 0);
  CHECK(sh("kill -PIPE $$; echo alive", 0, 0, buf, sizeof(buf), &st) == 0 && WIFEXITED(st) && !strcmp(buf, "alive\n"));
  sigset_t set;
  sigemptyset(&set);
  sigaddset(&set, SIGPIPE);
  CHECK(attr_flags(&attr, SETSIGDEF) == 0 && posix_spawnattr_setsigdefault(&attr, &set) == 0);
  CHECK(sh("kill -PIPE $$; echo alive", 0, &attr, buf, sizeof(buf), &st) == 0 && WIFSIGNALED(st) && WTERMSIG(st) == SIGPIPE);
  posix_spawnattr_destroy(&attr);
  CHECK(sigaction(SIGPIPE, &old, 0) == 0);
  CHECK(sh("kill -USR1 $$; echo alive", 0, 0, buf, sizeof(buf), &st) == 0 && WIFSIGNALED(st) && WTERMSIG(st) == 30);
  sigemptyset(&set);
  sigaddset(&set, SIGUSR1);
  CHECK(attr_flags(&attr, SETSIGMASK) == 0 && posix_spawnattr_setsigmask(&attr, &set) == 0);
  CHECK(sh("kill -USR1 $$; echo alive", 0, &attr, buf, sizeof(buf), &st) == 0 && WIFEXITED(st) && !strcmp(buf, "alive\n"));
  posix_spawnattr_destroy(&attr);

  // posix_spawnp searches the caller's PATH, not the one of the new environment.
  pid_t pid;
  char* args[] = {"sh", "-c", "exit 7", 0};
  char* env[] = {"PATH=/no/such/dir", 0};
  CHECK(posix_spawnp(&pid, "sh", 0, 0, args, env) == 0 && waitpid(pid, &st, 0) == pid && WEXITSTATUS(st) == 7);
  CHECK(setenv("PATH", "/no/such/dir", 1) == 0);
  CHECK(posix_spawnp(&pid, "sh", 0, 0, args, environ) == ENOENT);
  CHECK(unsetenv("PATH") == 0);
  CHECK(posix_spawnp(&pid, "", 0, 0, args, environ) == ENOENT);

  // Errors are results of posix_spawn, not a child that exits with 127.
  CHECK(posix_spawn(&pid, "/no/such/program", 0, 0, args, environ) == ENOENT);
  CHECK(posix_spawn(&pid, file, 0, 0, args, environ) == EACCES); // not executable
  CHECK(posix_spawn(&pid, "/usr", 0, 0, args, environ) == EACCES);
  CHECK(attr_flags(&attr, START_SUSPENDED) == 0);
  // The emulator has no suspended start (ENOTSUP); macOS starts the child stopped.
  int sr = posix_spawn(&pid, "/bin/sh", 0, &attr, args, environ);
  CHECK(sr == ENOTSUP || sr == 0);
  if (sr == 0) {
    kill(pid, SIGKILL);
    CHECK(waitpid(pid, &st, 0) == pid);
  }
  posix_spawnattr_destroy(&attr);

  // POSIX_SPAWN_SETEXEC: the child becomes sh; the file action applies to it.
  char* sx[] = {argv[0], "setexec", file, 0};
  CHECK(run(argv[0], sx, 0, 0, buf, sizeof(buf), &st) == 0 && WIFEXITED(st) && WEXITSTATUS(st) == 42 && !*buf);
  fd = open(file, O_RDONLY);
  CHECK(fd >= 0 && read(fd, buf, sizeof(buf)) == 9 && !memcmp(buf, "replaced\n", 9));
  close(fd);
  unlink(file);

  // A POSIX_SPAWN_SETEXEC that fails, after a close action for a socket with SO_NOSIGPIPE: a pipe that gets the
  // number later has nothing of the socket. macOS keeps the descriptor open, so it is closed here.
  int s[2], on = 1;
  CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, s) == 0 && setsockopt(s[1], SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on) == 0);
  CHECK(posix_spawn_file_actions_init(&fa) == 0 && posix_spawn_file_actions_addclose(&fa, s[1]) == 0);
  CHECK(attr_flags(&attr, SETEXEC) == 0);
  CHECK(posix_spawn(&pid, "/no/such/program", &fa, &attr, args, environ) == ENOENT);
  posix_spawn_file_actions_destroy(&fa);
  posix_spawnattr_destroy(&attr);
  close(s[0]);
  close(s[1]);
  CHECK(pipe(p) == 0 && p[1] == s[1]);
  CHECK(signal(SIGPIPE, count) != SIG_ERR);
  close(p[0]);
  CHECK(write(p[1], "x", 1) == -1 && errno == EPIPE && sigpipes == 1);
  close(p[1]);
  CHECK(sigaction(SIGPIPE, &old, 0) == 0);

  // system
  CHECK(test_system(0) != 0);
  st = test_system("exit 3");
  CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 3);
  st = test_system("kill -TERM $$");
  CHECK(WIFSIGNALED(st) && WTERMSIG(st) == SIGTERM);
  st = test_system("/no/such/program 2>/dev/null");
  CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 127);
  puts("proc-spawn: ok");
  return 0;
}
