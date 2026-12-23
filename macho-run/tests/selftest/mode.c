/* For tests/mode.sh, which runs one mode per call:
     cpus               the number of CPUs that the program sees: 1 under Unicorn
     env NAME...        NAME=VALUE or NAME unset, then how many variables start with EMU_
     spawn PATH ARGS    posix_spawn PATH and wait for it; spawn-env: with only SPAWNED=1 as the environment
     fork PATH ARGS     fork, execv and wait
     exec PATH ARGS     execv in this process
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <TargetConditionals.h>
#include <unistd.h>
#if !TARGET_OS_WATCH
#include <spawn.h>
#endif

extern char **environ;

#if !TARGET_OS_WATCH
static int result(pid_t pid)
{
  int status;

  if (waitpid(pid, &status, 0) != pid)
    return 99;
  return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}
#endif

int main(int argc, char **argv)
{
  const char *what = argc > 1 ? argv[1] : "cpus";

  if (!strcmp(what, "cpus")) {
    printf("cpus=%ld\n", sysconf(_SC_NPROCESSORS_ONLN));
  } else if (!strcmp(what, "env")) {
    int emu = 0;

    for (int i = 2; i < argc; i++) {
      const char *v = getenv(argv[i]);

      if (v)
        printf("%s=%s\n", argv[i], v);
      else
        printf("%s unset\n", argv[i]);
    }
    for (char **e = environ; *e; e++)
      emu += !strncmp(*e, "EMU_", 4);
    printf("emu=%d\n", emu);
#if !TARGET_OS_WATCH
  } else if (argc > 2 && (!strcmp(what, "spawn") || !strcmp(what, "spawn-env"))) {
    static char *only[] = { "SPAWNED=1", 0 };
    pid_t pid;

    if (posix_spawn(&pid, argv[2], 0, 0, argv + 2, what[5] ? only : environ))
      return 98;
    return result(pid);
  } else if (argc > 2 && !strcmp(what, "fork")) {
    pid_t pid = fork();

    if (pid == 0) {
      execv(argv[2], argv + 2);
      _exit(98);
    }
    return pid < 0 ? 97 : result(pid);
  } else if (argc > 2 && !strcmp(what, "exec")) {
    execv(argv[2], argv + 2);
    return 98;
#endif
  } else {
    return 2;
  }
  return 0;
}
