// A program, its child and its grandchild, each with a second thread, compute until something ends them. The harness
// kills the three processes and checks that no process of the loader is left.
#include <pthread.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>
#include "watchos-processes.h"

static void* spin(void* arg) {
  for (volatile unsigned long i = 0;; i++) {
  }
  return arg;
}

int main(void) {
  pthread_t t;

  if (fork() == 0)
    fork();
  pthread_create(&t, NULL, spin, NULL);
  char line[32];
  int n = snprintf(line, sizeof(line), "%d\n", (int)getpid());
  write(1, line, n);
  spin(NULL);
  return 0;
}
