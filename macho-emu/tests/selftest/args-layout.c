// The strings of argv and envp follow each other in memory, as on macOS. libuv's uv_setup_args computes the space
// for the process title from that. The exit code is the number of the first check that fails.
#include <string.h>

int main(int argc, char** argv, char** envp) {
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
  return i < 2 ? 3 : 0;
}
