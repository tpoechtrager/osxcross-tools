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
