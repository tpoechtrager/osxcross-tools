// Threads that ask for a mutex get it, although another one locks and unlocks it without a pause, and each critical
// section has the mutex alone. The host decides who runs, so the waiting times are printed with VERBOSE=1 but not
// checked: a thread that does not get the mutex at all ends in the time limit of the test. ROUNDS and OTHERS set the
// locks per thread and the number of threads that ask for the mutex now and then.
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#define CHECK(cond)                                                        \
  do {                                                                     \
    if (!(cond)) {                                                         \
      fprintf(stderr, "mutex-fairness: line %d: %s\n", __LINE__, #cond);   \
      _exit(1);                                                            \
    }                                                                      \
  } while (0)

enum { MAX_OTHERS = 32 };

static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
static int stop, rounds = 200, others = 4, inside, held, found_locked;
static unsigned long hog_locks;
static uint64_t* waits;

static uint64_t now(void) {
  struct timespec ts;

  CHECK(clock_gettime(CLOCK_MONOTONIC, &ts) == 0);
  return (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec;
}

static void section(int n) {
  CHECK(__atomic_add_fetch(&inside, 1, __ATOMIC_RELAXED) == 1);
  for (volatile int i = 0; i < n; i++)
    ;
  CHECK(__atomic_sub_fetch(&inside, 1, __ATOMIC_RELAXED) == 0);
}

static void* hog(void* a) {
  // Every other thread finds the mutex locked first.
  pthread_mutex_lock(&m);
  __atomic_store_n(&held, 1, __ATOMIC_RELEASE);
  while (__atomic_load_n(&found_locked, __ATOMIC_ACQUIRE) < others)
    usleep(50);
  pthread_mutex_unlock(&m);
  while (!__atomic_load_n(&stop, __ATOMIC_RELAXED)) {
    pthread_mutex_lock(&m);
    section(500);
    pthread_mutex_unlock(&m);
    __atomic_add_fetch(&hog_locks, 1, __ATOMIC_RELAXED);
  }
  return a;
}

static void* other(void* a) {
  uint64_t* w = a;

  CHECK(pthread_mutex_trylock(&m) == EBUSY);
  __atomic_add_fetch(&found_locked, 1, __ATOMIC_RELEASE);
  pthread_mutex_lock(&m);
  section(10);
  pthread_mutex_unlock(&m);
  // The other thread gets the mutex too, before the rounds that count.
  while (!__atomic_load_n(&hog_locks, __ATOMIC_RELAXED))
    usleep(50);

  for (int i = 0; i < rounds; i++) {
    uint64_t t = now();

    pthread_mutex_lock(&m);
    w[i] = now() - t;
    section(10);
    pthread_mutex_unlock(&m);
    usleep(50);
  }
  return NULL;
}

static int order(const void* a, const void* b) {
  uint64_t x = *(const uint64_t*)a, y = *(const uint64_t*)b;

  return (x > y) - (x < y);
}

int main(void) {
  pthread_t h, t[MAX_OTHERS];

  if (getenv("ROUNDS"))
    rounds = atoi(getenv("ROUNDS"));
  if (getenv("OTHERS"))
    others = atoi(getenv("OTHERS"));
  CHECK(rounds > 0 && others > 0 && others <= MAX_OTHERS);

  int n = rounds * others;
  CHECK((waits = calloc((size_t)n, sizeof *waits)) != NULL);
  CHECK(pthread_create(&h, NULL, hog, NULL) == 0);
  while (!__atomic_load_n(&held, __ATOMIC_ACQUIRE))
    usleep(50);
  for (int i = 0; i < others; i++)
    CHECK(pthread_create(&t[i], NULL, other, waits + i * rounds) == 0);
  for (int i = 0; i < others; i++)
    CHECK(pthread_join(t[i], NULL) == 0);
  unsigned long competing = __atomic_load_n(&hog_locks, __ATOMIC_RELAXED);
  __atomic_store_n(&stop, 1, __ATOMIC_RELAXED);
  CHECK(pthread_join(h, NULL) == 0);

  qsort(waits, (size_t)n, sizeof *waits, order);
  if (getenv("VERBOSE"))
    printf("wait: median %.1f us, 99 %% %.1f us, longest %.1f us; %lu locks of the other thread\n", waits[n / 2] / 1e3,
           waits[n * 99 / 100] / 1e3, waits[n - 1] / 1e3, competing);
  puts("mutex-fairness: ok");
  return 0;
}
