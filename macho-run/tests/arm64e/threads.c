/* Thread starts, destructors of keys, pthread_once, cancellation handlers and thread-local variables. Exits with the
   number of the check that failed. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(n, cond) \
  do { \
    if (!(cond)) { \
      printf("check %d failed\n", n); \
      exit(n); \
    } \
  } while (0)

static _Thread_local int local = 5;
static _Thread_local char zero[100];
static pthread_key_t key;
static pthread_once_t once = PTHREAD_ONCE_INIT;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static int once_ran, destroyed, cleaned;

static void init(void) {
  once_ran++;
}

static void destroy(void* p) {
  pthread_mutex_lock(&lock);
  destroyed += *(int*)p;
  pthread_mutex_unlock(&lock);
  free(p);
}

static void cleanup(void* p) {
  *(int*)p = 1;
}

static void* body(void* arg) {
  int* v = malloc(sizeof *v);

  pthread_once(&once, init);
  local += *(int*)arg;
  zero[99]++;
  *v = local;
  pthread_setspecific(key, v);
  pthread_cleanup_push(cleanup, &cleaned);
  if (*(int*)arg == 3)
    pthread_exit((void*)33L);
  pthread_cleanup_pop(0);
  return (void*)(long)(local + zero[99]);
}

static void at_fork(void) {
  cleaned++;
}

int main(void) {
  pthread_t t[4];
  int args[4] = {0, 1, 2, 3};
  long sum = 0;

  CHECK(1, !pthread_key_create(&key, destroy));
  for (int i = 0; i < 4; i++)
    CHECK(2, !pthread_create(&t[i], 0, body, &args[i]));
  for (int i = 0; i < 4; i++) {
    void* r;

    CHECK(3, !pthread_join(t[i], &r));
    sum += (long)r;
  }
  CHECK(4, sum == 6 + 7 + 8 + 33);
  CHECK(5, once_ran == 1 && destroyed == 5 + 6 + 7 + 8 && cleaned == 1 && local == 5);
  CHECK(6, !pthread_atfork(at_fork, 0, 0));
  puts("done");
  return 0;
}
