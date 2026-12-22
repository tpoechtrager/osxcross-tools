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
