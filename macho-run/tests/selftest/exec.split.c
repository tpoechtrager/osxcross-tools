/* exec and posix_spawn: descriptors, signals, paths, the working directory and children. */
//--- exec-children.c
// The children of a program are still its children after execve: wait() of the new program returns them, and nothing
// else. The harness passes one argument; the program starts itself with the pids of the children.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>
#include "watchos-processes.h"

int main(int argc, char** argv, char** envp) {
  int st;

  if (argc == 3) {
    pid_t first = atoi(argv[1]), second = atoi(argv[2]), a = wait(&st), b;
    if (a != first && a != second)
      return 1;
    if (!WIFEXITED(st) || WEXITSTATUS(st) != (a == first ? 5 : 6))
      return 2;
    b = wait(&st);
    if (b != (a == first ? second : first))
      return 3;
    return wait(&st) != -1 || errno != ECHILD ? 4 : 0;
  }

  char pids[2][16];
  for (int i = 0; i < 2; i++) {
    pid_t p = fork();
    if (p == 0) {
      usleep(100000 * (i + 1));
      _exit(5 + i);
    }
    if (p < 0)
      return 5;
    snprintf(pids[i], sizeof pids[i], "%d", (int)p);
  }

  char* args[] = {argv[0], pids[0], pids[1], 0};
  execve(argv[0], args, envp);
  return 6;
}
//--- exec-e2big.c
// Linux takes at most 32 pages for one argument or variable: execve fails with E2BIG and the program goes on. PAGE is
// the page size of the host, 0 where it has no such limit. With MODE=total the stack limit of the loader is 512 KiB,
// which leaves 128 KiB for all arguments and variables; MODE=relative also runs there. The exit code is the number of
// the first failed check.
#include <errno.h>
#include <fcntl.h>
#include <spawn.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

extern char** environ;
// not declared by older SDKs
int posix_spawn_file_actions_addchdir_np(posix_spawn_file_actions_t*, const char*);

#define MAX_SIZE (1 << 19) // ARG_MAX of Darwin is 1 MiB

static char text[MAX_SIZE + 1];

// A string of SIZE bytes with its NUL, starting with PREFIX.
static char* sized(const char* prefix, size_t size) {
  memset(text, 'x', size - 1);
  memcpy(text, prefix, strlen(prefix));
  text[size - 1] = 0;
  return text;
}

int main(int argc, char** argv) {
  const char* page = getenv("PAGE");
  const char* mode = getenv("MODE");
  size_t max = 32 * (page ? strtoul(page, 0, 10) : 0);

  if (argc == 3 && !strcmp(argv[1], "child"))
    return strlen(argv[2]) == max - 1 ? 0 : 1;

  if (mode && !strcmp(mode, "total")) {
    char* half = sized("", 70000);
    char* args[] = {argv[0], half, half, 0};
    execve(argv[0], args, environ);
    return errno == E2BIG ? 0 : 2;
  }

  // A host program by a relative name, in a directory with a long path that a file action enters: only the name
  // counts for the limit.
  if (mode && !strcmp(mode, "relative")) {
    char name[101], deep[30 * 101 + 1] = "";
    memset(name, 'd', 100);
    name[100] = 0;
    char* slash = strrchr(argv[0], '/');
    if (slash) {
      *slash = 0;
      if (chdir(argv[0]))
        return 6;
    }
    int top = open(".", O_RDONLY);
    for (int i = 0; i < 30; i++) {
      mkdir(name, 0755);
      if (chdir(name))
        return 7;
      strcat(strcat(deep, name), "/");
    }
    symlink("/bin/true", "t");
    if (fchdir(top))
      return 8;
    char* args[] = {"./t", sized("", 64500), 0, 0};
    args[2] = args[1];
    char* none[] = {0};
    posix_spawn_file_actions_t actions;
    posix_spawnattr_t attr;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addchdir_np(&actions, deep);
    posix_spawnattr_init(&attr);
    posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETEXEC);
    posix_spawn(0, "./t", &actions, &attr, args, none);
    return 9;
  }

  if (!max || max > MAX_SIZE)
    return 0;

  char* args[] = {argv[0], "child", sized("", max + 1), 0};
  execve(argv[0], args, environ);
  if (errno != E2BIG)
    return 3;

  char* envp[] = {sized("V=", max + 1), 0};
  args[2] = "short";
  execve(argv[0], args, envp);
  if (errno != E2BIG)
    return 4;

  // The longest string that Linux takes.
  char page_env[32] = "PAGE=";
  strcat(page_env, page);
  char* small[] = {page_env, 0};
  args[2] = sized("", max);
  execve(argv[0], args, small);
  return 5;
}
//--- exec-reused-stdin.c
// A pipe that takes the number of a closed standard input stays open across execv and posix_spawn (bash after
// "exec 0<&-"). The host's /bin/cat reads it. The exit code is the number of the first check that fails.
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#include "watchos-processes.h"

extern char** environ;

static int n;
#define CHECK(c) do { n++; if (!(c)) return n; } while (0)

static int cat(int use_spawn) {
  int in[2], out[2], status = -1;
  char* argv[] = {"cat", 0};
  char buf[8];
  pid_t pid;

  CHECK(pipe(in) == 0 && in[0] == 0 && pipe(out) == 0);
  CHECK(write(in[1], "hi", 2) == 2 && close(in[1]) == 0);
  if (use_spawn) {
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, out[1], 1);
    posix_spawn_file_actions_addclose(&fa, out[0]);
    CHECK(posix_spawn(&pid, "/bin/cat", &fa, 0, argv, environ) == 0);
  } else {
    pid = fork();
    if (pid == 0) {
      dup2(out[1], 1);
      close(out[0]);
      execv("/bin/cat", argv);
      _exit(9);
    }
    CHECK(pid > 0);
  }
  close(out[1]);
  CHECK(read(out[0], buf, sizeof(buf)) == 2 && buf[0] == 'h' && buf[1] == 'i');
  CHECK(waitpid(pid, &status, 0) == pid && status == 0);
  CHECK(close(out[0]) == 0 && close(0) == 0);
  return 0;
}

int main(void) {
  int r;

  CHECK(close(0) == 0);
  if ((r = cat(0)) != 0)
    return r;
  return cat(1);
}
//--- exec-sigmask.c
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
//--- exec-argv0.c
/* A program that is started with an argv[0] other than its path, which does not change getprogname, and with signals that its parent ignores. The .expected
   file is the output on macOS 27. */
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

static const char* handling(int sig) {
  struct sigaction sa;

  sigaction(sig, NULL, &sa);
  return sa.sa_handler == SIG_IGN ? "ignored" : sa.sa_handler == SIG_DFL ? "default" : "handler";
}

static void handler(int sig) {
  (void)sig;
}

int main(int argc, char** argv) {
  char* args[] = {"other name", "child", NULL};
  char* login[] = {"-login", "last", NULL};
  int status;
  pid_t pid;

  if (argc > 1 && (!strcmp(argv[1], "child") || !strcmp(argv[1], "last"))) {
    printf("%s: %s HUP %s, INT %s, USR1 %s, PIPE %s, CHLD %s\n", argv[1], argv[0], handling(SIGHUP), handling(SIGINT),
           handling(SIGUSR1), handling(SIGPIPE), handling(SIGCHLD));
    printf("name %s\n", strrchr(argv[0], '/') || strcmp(getprogname(), argv[0]) ? "of the file" : "of argv[0]");
    fflush(stdout);
    return 0;
  }

  signal(SIGHUP, SIG_IGN);
  signal(SIGINT, SIG_DFL);
  signal(SIGUSR1, handler);
  signal(SIGPIPE, SIG_IGN);

  if (posix_spawn(&pid, argv[0], NULL, NULL, args, environ) || waitpid(pid, &status, 0) != pid)
    return 1;
  printf("status %d\n", status);
  fflush(stdout);

  signal(SIGPIPE, SIG_DFL);
  execv(argv[0], login);
  return 1;
}
//--- exec-argv0.expected
child: other name HUP ignored, INT default, USR1 default, PIPE ignored, CHLD default
name of the file
status 0
last: -login HUP ignored, INT default, USR1 default, PIPE default, CHLD default
name of the file
//--- exec-path-chdir.c
/* _NSGetExecutablePath() of a program started by a relative path, after it changed the working
   directory. */
#include <mach-o/dyld.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

int main(int argc, char** argv) {
  if (argc > 1 && !strcmp(argv[1], "child")) {
    char path[4096];
    uint32_t n = sizeof path;
    if (chdir("/"))
      return 1;
    int r = _NSGetExecutablePath(path, &n);
    printf("executable path: %d, names a file %d\n", r, !r && access(path, X_OK) == 0);
    return 0;
  }

  char dir[4096];
  snprintf(dir, sizeof dir, "%s", argv[0]);
  char* slash = strrchr(dir, '/');
  if (!slash || (*slash = 0, chdir(dir)))
    return 1;
  char relative[4096];
  snprintf(relative, sizeof relative, "./%s", slash + 1);
  fflush(stdout);
  pid_t pid = fork();
  if (!pid) {
    execl(relative, relative, "child", (char*)NULL);
    _exit(1);
  }
  int status = 0;
  waitpid(pid, &status, 0);
  printf("exit %d\n", WEXITSTATUS(status));
  return 0;
}
//--- exec-path-chdir.expected
executable path: 0, names a file 1
exit 0
//--- exec-shebang.c
/* execve() of a script whose #! line names a Mach-O program; a script as the interpreter is ENOEXEC. The output is
   that of macOS 26. */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static void run(const char* path, char* const* argv, char* const* envp) {
  fflush(stdout);
  pid_t pid = fork();
  if (!pid) {
    execve(path, argv, envp);
    printf("execve: %d\n", errno);
    fflush(stdout);
    _exit(1);
  }
  int st = 0;
  waitpid(pid, &st, 0);
  printf("exit %d\n", WEXITSTATUS(st));
}

static int write_script(const char* path, const char* first) {
  FILE* f = fopen(path, "w");
  if (!f)
    return 1;
  fprintf(f, "#!%s\nbody\n", first);
  fclose(f);
  return chmod(path, 0755);
}

int main(int argc, char** argv) {
  if (argc > 1 && !strcmp(argv[1], "-a")) { /* the interpreter */
    const char* dir = strrchr(argv[0], '/');
    printf("[interpreter]");
    for (int i = 1; i < argc; i++) { /* the paths without the directory */
      const char* s = argv[i];
      if (dir && !strncmp(s, argv[0], (size_t)(dir - argv[0]) + 1))
        s += dir - argv[0] + 1;
      printf("[%s]", s);
    }
    printf("\n");
    return 0;
  }

  char dir[1024], one[1100], two[1100], line[1200], script[1100];
  snprintf(dir, sizeof dir, "%s", argv[0]);
  char* slash = strrchr(dir, '/');
  if (!slash)
    return 1;
  *slash = 0;
  snprintf(one, sizeof one, "%s/shebang-one", dir);
  snprintf(two, sizeof two, "%s/shebang-two", dir);
  snprintf(line, sizeof line, "%s  -a   b c  # comment", argv[0]);
  if (write_script(one, line) || write_script(two, one))
    return 1;
  extern char** environ;
  char* args[] = {"ignored", "x", "y z", NULL};
  run(one, args, environ);
  run(two, args, environ);
  unlink(one);
  unlink(two);
  return 0;
}
//--- exec-shebang.expected
[interpreter][-a][b][c][shebang-one][x][y z]
exit 0
execve: 8
exit 1
//--- fork-exec.c
// fork followed by dup2, close, execve or _exit in the child, as Apple's ar (which starts ranlib) and otool (which starts
// otool-classic) use it. The parent must find its registers, descriptors and memory as before.
// The harness passes one argument; the program starts itself without arguments as the child.
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include "watchos-processes.h"

static int run_child(char** argv, char** envp, int mode, int* out) {
  int fds[2];
  if (pipe(fds)) return -1;
  // values that live in callee-saved registers across fork
  long a = 11, b = 22, c = 33, d = 44, e = 55, f = 66;
  pid_t pid = fork();
  if (pid < 0) return -2;
  if (pid == 0) {
    if (mode == 0) {  // output through a pipe, then another program
      dup2(fds[1], 1);
      close(fds[0]);
      close(fds[1]);
      char* args[] = {argv[0], 0};
      execve(argv[0], args, envp);
    } else if (mode == 1) {
      _exit(3);
    } else if (mode == 2) {  // a program that does not exist
      char* args[] = {"nonexistent", 0};
      execve("/nonexistent/program", args, envp);
      _exit(127);
    }
    _exit(99);
  }
  if (a != 11 || b != 22 || c != 33 || d != 44 || e != 55 || f != 66) return -3;
  close(fds[1]);
  char buf[64] = {0};
  ssize_t n = read(fds[0], buf, sizeof(buf) - 1);
  close(fds[0]);
  if (mode == 0 && (n <= 0 || strcmp(buf, "child\n"))) return -4;
  if (mode != 0 && n != 0) return -5;
  int status = 0;
  if (waitpid(pid, &status, 0) != pid || !WIFEXITED(status)) return -6;
  *out = WEXITSTATUS(status);
  return 0;
}

int main(int argc, char** argv, char** envp) {
  if (argc == 1) {  // the program that the child starts
    write(1, "child\n", 6);
    return 0;
  }
  int st = -1;
  if (run_child(argv, envp, 0, &st) || st != 0) return 1;
  if (run_child(argv, envp, 1, &st) || st != 3) return 2;
  if (run_child(argv, envp, 2, &st) || st != 127) return 3;
  // the descriptors of the parent are as before: the standard output still works and 3 is not the pipe left over
  if (write(1, "parent ok\n", 10) != 10) return 4;
  int fd = open("/dev/null", O_RDONLY);
  if (fd < 3) return 5;
  close(fd);
  return 0;
}
//--- spawn-self.c
// The harness passes one argument. The child gets only argv[0].
#include <spawn.h>
#include <sys/wait.h>

int main(int argc, char **argv) {
  if (argc == 1) {
    // The parent reports 40 plus the signal of the bad write (SIGSEGV).
    *(volatile int *)0 = 1;
    return 1;
  }

  char *args[] = {argv[0], 0};
  char *env[] = {0};
  pid_t pid;
  int status;

  if (posix_spawn(&pid, argv[0], 0, 0, args, env))
    return 2;

  if (waitpid(pid, &status, 0) != pid || !WIFSIGNALED(status))
    return 3;

  return 40 + WTERMSIG(status);
}
//--- spawn-chdir.c
// posix_spawn with a relative path looks it up in the directory that the file actions change to. The exit code is the
// number of the first check that fails.
#include <mach-o/dyld.h>
#include <spawn.h>
#include <stdint.h>
#include <string.h>
#include <sys/param.h>
#include <sys/wait.h>
#include <unistd.h>
#include "watchos-processes.h"

// The iOS SDK marks it unavailable.
int add_chdir(posix_spawn_file_actions_t*, const char*) __asm("_posix_spawn_file_actions_addchdir_np");

extern char** environ;

static int n;
#define CHECK(c) do { n++; if (!(c)) return n; } while (0)

int main(int argc, char** argv) {
  char path[MAXPATHLEN], name[MAXPATHLEN];
  uint32_t size = sizeof path;
  posix_spawn_file_actions_t fa;
  pid_t pid;
  int status;

  if (argc > 1 && !strcmp(argv[1], "child"))
    return 7;

  CHECK(_NSGetExecutablePath(path, &size) == 0);
  char* slash = strrchr(path, '/');
  CHECK(slash != NULL);
  *slash = '\0';
  CHECK(strlcpy(name, "./", sizeof name) < sizeof name && strlcat(name, slash + 1, sizeof name) < sizeof name);
  CHECK(chdir("/") == 0);
  CHECK(posix_spawn_file_actions_init(&fa) == 0);
  CHECK(add_chdir(&fa, path) == 0);
  char* args[] = {name, "child", NULL};
  CHECK(posix_spawn(&pid, name, &fa, NULL, args, environ) == 0);
  CHECK(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 7);
  return 0;
}
//--- args-layout.c
// The strings of argv and envp follow each other in memory, as on macOS. libuv's uv_setup_args computes the space
// for the process title from that. main's fourth argument is the array of apple strings behind envp, the first of them
// executable_path=. The exit code is the number of the first check that fails.
#include <stdlib.h>
#include <string.h>

// unsetenv moves the entries of envp: apple must still be the array behind it.
__attribute__((constructor)) static void drop(void) {
  setenv("CC", "3", 1);
}

int main(int argc, char** argv, char** envp, char** apple) {
  char* next = argv[0];
  int i;

  for (i = 0; i < argc; i++) {
    if (argv[i] != next)
      return 1;
    next += strlen(next) + 1;
  }
  for (i = 0; envp[i]; i++) {
    if (envp[i] != next)
      return 2;
    next += strlen(next) + 1;
  }
  if (i < 2)
    return 3;
  if (!apple || apple != envp + i + 1)
    return 4;
  if (!apple[0] || strncmp(apple[0], "executable_path=", 16))
    return 5;
  if (!strstr(apple[0] + 16, "args-layout"))
    return 6;
  for (i = 0; apple[i]; i++)
    ;
  return 0;
}
