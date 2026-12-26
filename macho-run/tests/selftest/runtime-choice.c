/* For tests/runtime-choice.sh. With an argument "spawn" or "exec" it starts itself that way. Without one, and in the
   started program, it prints the names of its environment variables and returns 42. */
#include <spawn.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;
int mrun_not_there(void);

int main(int argc, char **argv) {
#ifdef USE_STAT
  struct stat st;
  if (stat(".", &st)) /* stat$INODE64 on x86_64 macOS */
    return 1;
#endif
#ifdef USE_UNDEFINED
  if (mrun_not_there())
    return 1;
#endif
  if (argc > 1 && strcmp(argv[1], "child")) {
    char *args[] = {argv[0], "child", 0};
    pid_t pid;
    int status;

    if (!strcmp(argv[1], "exec")) {
      execv(argv[0], args);
      return 1;
    }
    if (posix_spawn(&pid, argv[0], 0, 0, args, environ) || waitpid(pid, &status, 0) != pid)
      return 1;
    return WEXITSTATUS(status);
  }
  for (char **e = environ; *e; e++)
    printf("%.*s\n", (int)strcspn(*e, "="), *e);
  return 42;
}
