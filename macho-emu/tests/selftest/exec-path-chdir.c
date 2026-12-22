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
