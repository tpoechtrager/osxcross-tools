/* A cancellation in the initializer of pthread_once: the next caller runs it again, and so does one of the threads that
   wait. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#define CHECK(x) \
  do { \
    if (!(x)) { \
      printf("thr-once-cancel: line %d failed\n", __LINE__); \
      exit(1); \
    } \
  } while (0)

#define WAITERS 4

static pthread_once_t once = PTHREAD_ONCE_INIT, waited = PTHREAD_ONCE_INIT;
static int attempts, running, done;

static void cancels(void) {
  if (++attempts == 1) {
    pthread_cancel(pthread_self());
    pthread_testcancel();
  }
}

/* A handler that was there before the call can use the same control. */
static void again(void* arg) {
  pthread_once(&once, cancels);
  *(int*)arg = attempts;
}

static void* first(void* arg) {
  pthread_cleanup_push(again, arg);
  pthread_once(&once, cancels);
  pthread_cleanup_pop(0);
  return 0;
}

static void slow(void) {
  if (__atomic_add_fetch(&running, 1, __ATOMIC_SEQ_CST) == 1) {
    for (;;)
      usleep(1000);
  }
  usleep(10000);
  done = 1;
}

static void* caller(void* arg) {
  pthread_once(&waited, slow);
  CHECK(done);
  return arg;
}

int main(void) {
  pthread_t th[WAITERS + 1];
  void* result = 0;
  int seen = 0;

  CHECK(pthread_create(&th[0], 0, first, &seen) == 0);
  CHECK(pthread_join(th[0], &result) == 0 && result == PTHREAD_CANCELED);
  CHECK(seen == 2 && attempts == 2);
  pthread_once(&once, cancels);
  CHECK(attempts == 2);

  CHECK(pthread_create(&th[0], 0, caller, 0) == 0);
  while (!__atomic_load_n(&running, __ATOMIC_SEQ_CST))
    usleep(1000);
  for (int i = 1; i <= WAITERS; i++)
    CHECK(pthread_create(&th[i], 0, caller, 0) == 0);
  usleep(50000);
  CHECK(pthread_cancel(th[0]) == 0);
  CHECK(pthread_join(th[0], &result) == 0 && result == PTHREAD_CANCELED);
  for (int i = 1; i <= WAITERS; i++)
    CHECK(pthread_join(th[i], &result) == 0 && result == 0);
  CHECK(running == 2);
  puts("ok");
  return 0;
}
