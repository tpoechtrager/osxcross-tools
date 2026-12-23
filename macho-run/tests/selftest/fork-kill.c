// A program, its child and its grandchild, each with a second thread, compute until something ends them. The harness
// kills the three processes and checks that no process of the loader is left. With an argument the child comes from vfork,
// and the first thread of the program waits for it.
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

static void print_pid(void) {
  char line[32];
  int n = snprintf(line, sizeof(line), "%d\n", (int)getpid());
  write(1, line, n);
}

int main(int argc, char** argv) {
  pthread_t t;

  if (argc > 1) {
    pthread_create(&t, NULL, spin, NULL);
    print_pid();
    if (vfork() == 0) {
      fork();
      print_pid();
      spin(NULL);
    }
    spin(NULL);
  }

  if (fork() == 0)
    fork();
  pthread_create(&t, NULL, spin, NULL);
  print_pid();
  spin(NULL);
  return 0;
}
