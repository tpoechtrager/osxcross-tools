/* A pthread_create that fails for lack of memory does not disturb the threads that others create and join: the
   thread number of the failed one may be taken at once. */
#include <pthread.h>
#include <stdio.h>

static volatile int stop;

static void* never(void* a) {
  return a;
}

static void* fail(void* a) {
  pthread_attr_t attr;
  pthread_t t;

  pthread_attr_init(&attr);
  pthread_attr_setstacksize(&attr, (size_t)1 << (sizeof(void*) == 8 ? 46 : 31));
  while (!stop)
    if (!pthread_create(&t, &attr, never, 0))
      return (void*)1;
  return a;
}

static void* work(void* a) {
  return a;
}

static void* create(void* a) {
  pthread_t t;
  void* r;

  for (long i = 1; i <= 1000 && !stop; i++) {
    if (pthread_create(&t, 0, work, (void*)i) || pthread_join(t, &r) || r != (void*)i) {
      printf("thread %ld: create or join went wrong\n", i);
      stop = 1;
      return (void*)1;
    }
  }
  return a;
}

int main(void) {
  pthread_t f[4], c[4];
  void* r;
  int bad = 0;

  for (int i = 0; i < 4; i++)
    if (pthread_create(&f[i], 0, fail, 0) || pthread_create(&c[i], 0, create, 0))
      return 1;
  for (int i = 0; i < 4; i++) {
    pthread_join(c[i], &r);
    bad |= r != 0;
  }
  stop = 1;
  for (int i = 0; i < 4; i++) {
    pthread_join(f[i], &r);
    bad |= r != 0;
  }
  return bad;
}
