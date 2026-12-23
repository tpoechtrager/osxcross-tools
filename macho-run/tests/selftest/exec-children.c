// The children of a program are still its children after execve: wait() of the new program returns them, and nothing
// else. The harness passes one argument; the program starts itself with the pids of the children.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>
#include "watchos-processes.h"

int main(int argc, char** argv, char** envp) {
  int st;

  if (argc == 3) {
    pid_t first = atoi(argv[1]), second = atoi(argv[2]), a = wait(&st), b;
    if (a != first && a != second)
      return 1;
    if (!WIFEXITED(st) || WEXITSTATUS(st) != (a == first ? 5 : 6))
      return 2;
    b = wait(&st);
    if (b != (a == first ? second : first))
      return 3;
    return wait(&st) != -1 || errno != ECHILD ? 4 : 0;
  }

  char pids[2][16];
  for (int i = 0; i < 2; i++) {
    pid_t p = fork();
    if (p == 0) {
      usleep(100000 * (i + 1));
      _exit(5 + i);
    }
    if (p < 0)
      return 5;
    snprintf(pids[i], sizeof pids[i], "%d", (int)p);
  }

  char* args[] = {argv[0], pids[0], pids[1], 0};
  execve(argv[0], args, envp);
  return 6;
}
