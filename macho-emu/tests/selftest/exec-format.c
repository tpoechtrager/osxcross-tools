/* execve of files that the host cannot run: the call fails with the errno of Darwin and the program goes on. A shell
   runs a script without a #! line itself after ENOEXEC. posix_spawn fails the same way, posix_spawnp runs such a file
   with /bin/sh. The exit code is the number of the first check that fails. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include "watchos-processes.h"

#if !TARGET_OS_WATCH
/* Declared here: the iOS 4.2 SDK has no spawn.h. */
int posix_spawn(pid_t*, const char*, const void*, const void*, char* const[], char* const[]);
int posix_spawnp(pid_t*, const char*, const void*, const void*, char* const[], char* const[]);
#endif

static int n;
#define CHECK(c) do { n++; if (!(c)) { fprintf(stderr, "check %d: errno %d\n", n, errno); return n; } } while (0)

static int run(const char* path, const char* text) { /* errno of execve */
  char *argv[] = {(char*)path, 0}, *envp[] = {0};
  if (text) {
    FILE* f = fopen(path, "w");
    if (!f)
      return -1;
    fputs(text, f);
    fclose(f);
    chmod(path, 0755);
  }
  errno = 0;
  execve(path, argv, envp);
  int e = errno;
  if (text)
    unlink(path);
  return e;
}

/* The error of posix_spawn or posix_spawnp, else 100 + the exit status. */
static int spawned(int search, const char* path) {
  char *argv[] = {(char*)path, 0}, *envp[] = {0};
  pid_t pid;
  int st;
  int e = search ? posix_spawnp(&pid, path, 0, 0, argv, envp) : posix_spawn(&pid, path, 0, 0, argv, envp);
  if (e)
    return e;
  return waitpid(pid, &st, 0) == pid && WIFEXITED(st) ? 100 + WEXITSTATUS(st) : -1;
}

static int write_script(char* path, const char* text) { /* PATH: a mkstemp template */
  int fd = mkstemp(path);
  int ok = fd >= 0 && write(fd, text, strlen(text)) == (ssize_t)strlen(text);
  return fd >= 0 && close(fd) == 0 && chmod(path, 0755) == 0 && ok;
}

int main(void) {
  char name[] = "/tmp/exec-format.XXXXXX";
  int fd = mkstemp(name), st;

  CHECK(fd >= 0 && close(fd) == 0);
  CHECK(run(name, "echo script\n") == ENOEXEC);
  CHECK(run(name, "") == ENOEXEC);
  CHECK(run(name, "#!/nonexistent/interpreter -x\n") == ENOENT);
  char script[] = "/tmp/exec-format.XXXXXX", line[64]; /* the interpreter is a script */
  int sfd = mkstemp(script);
  CHECK(sfd >= 0 && write(sfd, "#!/bin/sh\n", 10) == 10 && close(sfd) == 0 && chmod(script, 0755) == 0);
  snprintf(line, sizeof line, "#!%s\n", script);
  int e = run(name, line);
  unlink(script);
  CHECK(e == ENOEXEC);
  char inner[] = "/tmp/exec-format.XXXXXX", outer[] = "/tmp/exec-format.XXXXXX", plain[] = "/tmp/exec-format.XXXXXX";
  CHECK(write_script(inner, "#!/bin/sh\nexit 7\n"));
  snprintf(line, sizeof line, "#!%s\n", inner);
  CHECK(write_script(outer, line));
  CHECK(write_script(plain, "exit 9\n"));
  CHECK(spawned(0, inner) == 107);
  CHECK(spawned(0, outer) == ENOEXEC);
  CHECK(spawned(0, plain) == ENOEXEC);
  CHECK(spawned(1, inner) == 107);
  CHECK(spawned(1, outer) == 100); /* /bin/sh reads the script: its only line is a comment */
  CHECK(spawned(1, plain) == 109);
  setenv("PATH", "/tmp", 1);
  CHECK(spawned(1, plain + 5) == 109); /* found in PATH */
  unlink(inner);
  unlink(outer);
  unlink(plain);
  CHECK(run("/tmp", NULL) == EACCES);
  CHECK(run("/nonexistent/program", NULL) == ENOENT);
  pid_t pid = fork(); /* also in the child of a fork, which then runs a program that exists */
  if (pid == 0) {
    if (run(name, "exit 3\n") != ENOEXEC)
      _exit(1);
    execl("/bin/sh", "sh", "-c", "exit 21", (char*)0);
    _exit(2);
  }
  CHECK(pid > 0 && waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 21);
  puts("exec-format: ok");
  return 0;
}
