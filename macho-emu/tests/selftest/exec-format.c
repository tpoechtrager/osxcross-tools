/* execve of files that the host cannot run: the call fails with the errno of Darwin and the program goes on. A shell
   runs a script without a #! line itself after ENOEXEC. The exit code is the number of the first check that fails. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include "watchos-processes.h"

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
