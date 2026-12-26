// A fork with the shadow memory of the parent. The child has a thread and a lock of its own.
#include <pthread.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static int counter;

static void *add(void *arg) {
  pthread_mutex_lock(&mutex);
  counter++;
  pthread_mutex_unlock(&mutex);
  return arg;
}

int main(void) {
  pthread_t t;
  int status = 0;
  pthread_create(&t, 0, add, 0);
  add(0);
  pthread_join(t, 0);
  pid_t child = fork();
  if (child == 0) {
    add(0);
    _exit(counter);
  }
  waitpid(child, &status, 0);
  printf("child %d, parent %d\n", WEXITSTATUS(status), counter);
  return 0;
}
