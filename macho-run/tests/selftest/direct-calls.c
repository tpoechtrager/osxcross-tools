// The functions of the native helper that the C library calls in place of system calls (mrun-direct.h). With
// EXPECT=direct, native x86_64 programs with real threads, all are there and in use. In the other modes there is none,
// and the same calls work through the loader.
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define CHECK(cond)                                                      \
  do {                                                                   \
    if (!(cond)) {                                                       \
      fprintf(stderr, "direct-calls: line %d: %s\n", __LINE__, #cond);   \
      _exit(1);                                                          \
    }                                                                    \
  } while (0)

extern int __ulock_wait(uint32_t operation, void* addr, uint64_t value, uint32_t microseconds);
extern int __ulock_wake(uint32_t operation, void* addr, uint64_t value);

extern long (*mrun_direct_clock)(long kind, long time[2]);
extern long (*mrun_direct_wake)(volatile void* addr, long n);
extern long (*mrun_direct_yield)(void);
extern long (*mrun_direct_barrier)(long command);
extern const volatile int* mrun_direct_pid;

static long (*real_clock)(long, long[2]);
static long (*real_wake)(volatile void*, long);
static long (*real_yield)(void);

// What the main thread called.
static pthread_t main_thread;
static int clocks, woken, yields;

static long count_clock(long kind, long time[2]) {
  if (pthread_equal(pthread_self(), main_thread))
    clocks++;
  return real_clock(kind, time);
}

static long count_wake(volatile void* addr, long n) {
  long k = real_wake(addr, n);

  if (pthread_equal(pthread_self(), main_thread) && k > 0)
    woken += (int)k;
  return k;
}

static long count_yield(void) {
  if (pthread_equal(pthread_self(), main_thread))
    yields++;
  return real_yield();
}

static unsigned word;
static void* wait_on_word(void* a) {
  CHECK(__ulock_wait(1, &word, 0, 60000000) == 0);
  return a;
}

static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
static int asking;
static void* lock_mutex(void* a) {
  __atomic_store_n(&asking, 1, __ATOMIC_SEQ_CST);
  pthread_mutex_lock(&m);
  pthread_mutex_unlock(&m);
  return a;
}

int main(void) {
  const char* expect = getenv("EXPECT");
  int direct = expect && !strcmp(expect, "direct");
  struct timespec a, b;
  pthread_t t;

  CHECK(!mrun_direct_clock == !direct && !mrun_direct_wake == !direct && !mrun_direct_yield == !direct);
  CHECK(!mrun_direct_barrier == !direct && (!direct || !mrun_direct_barrier(2)));
  CHECK(!mrun_direct_pid == !direct && (!direct || *mrun_direct_pid == getpid()));
  main_thread = pthread_self();
  if (direct) {
    real_clock = mrun_direct_clock;
    real_wake = mrun_direct_wake;
    real_yield = mrun_direct_yield;
    mrun_direct_clock = count_clock;
    mrun_direct_wake = count_wake;
    mrun_direct_yield = count_yield;
  }

  CHECK(clock_gettime(CLOCK_MONOTONIC, &a) == 0 && clock_gettime(CLOCK_MONOTONIC, &b) == 0);
  CHECK(clocks == 2 * direct && (b.tv_sec > a.tv_sec || (b.tv_sec == a.tv_sec && b.tv_nsec >= a.tv_nsec)));

  yields = 0;
  CHECK(sched_yield() == 0 && yields == direct);

  CHECK(pthread_create(&t, NULL, wait_on_word, NULL) == 0);
  woken = 0;
  while (__ulock_wake(1, &word, 0) != 0)
    usleep(100);
  CHECK(woken == direct && pthread_join(t, NULL) == 0);

  // The unlock wakes the thread that waits. A real thread needs no yield for it. Only the wake shows that the thread did
  // wait, so a round counts if there was one. Nothing guarantees that the other thread gets that far within a
  // millisecond, but not 1000 times in a row is a fault. Without the direct functions, one round shows that it works.
  for (int waited = 0, i = 0; !waited; i++) {
    CHECK(i < 1000 && pthread_mutex_lock(&m) == 0);
    asking = 0;
    CHECK(pthread_create(&t, NULL, lock_mutex, NULL) == 0);
    while (!__atomic_load_n(&asking, __ATOMIC_SEQ_CST))
      usleep(100);
    usleep(1000);
    woken = yields = 0;
    CHECK(pthread_mutex_unlock(&m) == 0);
    waited = !direct || woken == 1;
    CHECK(yields == 0 && pthread_join(t, NULL) == 0);
  }
  puts("direct-calls: ok");
  return 0;
}
