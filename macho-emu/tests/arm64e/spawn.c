/* Starts itself with posix_spawn, fork and execve. Every process prints one line; argv[1] is what it does. */
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

static int twice(int x) {
  return 2 * x;
}

static int (*volatile signed_before_fork)(int);

int main(int argc, char** argv) {
  const char* mode = argc > 1 ? argv[1] : "parent";
  char* child[] = {argv[0], "child", 0};
  char* last[] = {argv[0], "last", 0};
  int status = 0;
  pid_t pid;

  setvbuf(stdout, 0, _IONBF, 0);
  if (!strcmp(mode, "child") || !strcmp(mode, "last")) {
    printf("%s\n", mode);
    return 4;
  }
  signed_before_fork = twice;
  if (posix_spawn(&pid, argv[0], 0, 0, child, environ) || waitpid(pid, &status, 0) != pid || WEXITSTATUS(status) != 4)
    return 1;
  pid = fork();
  if (!pid) {
    int r = signed_before_fork(21);

    printf("fork %d\n", r);
    _exit(5);
  }
  if (waitpid(pid, &status, 0) != pid || WEXITSTATUS(status) != 5)
    return 2;
  execve(argv[0], last, environ);
  return 3;
}
