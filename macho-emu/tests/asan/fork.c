// A fork while another thread allocates: the child allocates, frees and reports its own error, the parent goes on.
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

static volatile int stop;

static void* busy(void* arg) {
  while (!stop)
    free(malloc(100));
  return arg;
}

int main(void) {
  pthread_t t;
  int st;
  char* p = malloc(8);

  pthread_create(&t, NULL, busy, NULL);
  for (int i = 0; i < 20; i++) {
    pid_t pid = fork();
    if (pid == 0) {
      for (int k = 0; k < 100; k++)
        free(malloc(k * 50));
      if (i == 19)
        p[8] = 1;
      _exit(i);
    }
    if (waitpid(pid, &st, 0) != pid || (i < 19 && (!WIFEXITED(st) || WEXITSTATUS(st) != i)))
      return 1;
  }
  stop = 1;
  pthread_join(t, NULL);
  p[7] = 1;
  free(p);
  printf("the child ended with an error: %d\n", st != 0);
  return 0;
}
