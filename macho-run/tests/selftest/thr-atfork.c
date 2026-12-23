/* Threads that call pthread_atfork at the same time: fork runs every handler. Each round is a child
   process with an empty list of its own. */
#include <pthread.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>

#define N 4
#define EACH 8
static int ran;
static volatile int ready;

static void prepare(void) {
  ran++;
}

static void* work(void* a) {
  __atomic_add_fetch(&ready, 1, __ATOMIC_SEQ_CST);
  while (ready != N)
    ;
  for (int i = 0; i < EACH; i++)
    pthread_atfork(prepare, 0, 0);
  return a;
}

static int round_of_threads(void) {
  pthread_t t[N];

  for (int i = 0; i < N; i++)
    if (pthread_create(&t[i], 0, work, 0))
      return 2;
  for (int i = 0; i < N; i++)
    pthread_join(t[i], 0);

  pid_t p = fork();
  if (!p)
    _exit(0);
  waitpid(p, 0, 0);
  if (ran != N * EACH)
    printf("%d of %d handlers ran\n", ran, N * EACH);
  return ran != N * EACH;
}

int main(void) {
  for (int r = 0; r < 30; r++) {
    int st = 0;
    pid_t p = fork();

    if (!p) {
      int rc = round_of_threads();
      fflush(stdout);
      _exit(rc);
    }
    if (p < 0 || waitpid(p, &st, 0) != p || st)
      return 1;
  }
  return 0;
}
