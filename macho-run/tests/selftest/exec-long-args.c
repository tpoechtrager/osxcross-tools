// Arguments and environment strings longer than a path must reach a new program whole, and more than ARG_MAX fails
// with E2BIG. The child is this program again, or the host's shell. The exit code is the number of the first failed
// check.
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
// Declared here: the iOS 4.2 SDK has no spawn.h, and the watchOS SDKs mark the functions unavailable.
int posix_spawn(int*, const char*, const void*, const void*, char* const[], char* const[]);

#define LONG 30000
static char arg[LONG + 1], env[LONG + 3], huge[100001];

static int run(const char* path, char** argv, char** envp) {
  int pid, status;
  int err = posix_spawn(&pid, path, 0, 0, argv, envp);

  if (err)
    return 100 + err;
  if (waitpid(pid, &status, 0) != pid || !WIFEXITED(status))
    return 99;
  return WEXITSTATUS(status);
}

int main(int argc, char** argv) {
  if (argc == 3) {
    const char* v = getenv("V");
    return strlen(argv[2]) == LONG && argv[2][LONG - 1] == 'e' && v && strlen(v) == LONG && v[LONG - 1] == 'v' ? 0 : 1;
  }

  memset(arg, 'a', LONG);
  arg[LONG - 1] = 'e';
  memset(env, 'v', LONG + 2);
  env[0] = 'V';
  env[1] = '=';
  char* envp[] = {env, 0};
  char* self[] = {argv[0], "child", arg, 0};

  if (run(argv[0], self, envp) != 0)
    return 1;

  char* sh[] = {"sh", "-c", "[ ${#1} = 30000 ] && [ ${#V} = 30000 ]", "sh", arg, 0};

  if (run("/bin/sh", sh, envp) != 0)
    return 2;

  memset(huge, 'h', sizeof huge - 1);
  char* big[20] = {"sh", "-c", ":"};

  for (int i = 3; i < 19; i++)
    big[i] = huge;

  if (run("/bin/sh", big, envp) != 100 + E2BIG)
    return 3;

  return 0;
}
