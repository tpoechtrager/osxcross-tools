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
