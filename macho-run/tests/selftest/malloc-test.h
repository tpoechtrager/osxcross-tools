// Shared by the tests of the heap (malloc-*.c). CHECK ends the test with the number of its line modulo 200 plus 1.
#include <malloc/malloc.h>
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x)                                          \
  do {                                                    \
    if (!(x)) {                                           \
      fprintf(stderr, "line %d: %s\n", __LINE__, #x);     \
      _Exit(__LINE__ % 200 + 1);                          \
    }                                                     \
  } while (0)

// Flags and pointers that threads share. SET publishes what the thread has written before, GET sees it.
#define GET(x) __atomic_load_n(&(x), __ATOMIC_ACQUIRE)
#define SET(x, v) __atomic_store_n(&(x), v, __ATOMIC_RELEASE)

// Through these pointers, Clang neither drops a call nor uses what it knows about the result or about freed memory.
static void* (*volatile alloc)(size_t) = malloc;
__attribute__((unused)) static void* (*volatile alloc_zero)(size_t, size_t) = calloc;
__attribute__((unused)) static void* (*volatile resize)(void*, size_t) = realloc;
static void (*volatile release)(void*) = free;

__attribute__((unused)) static malloc_statistics_t heap_statistics(void) {
  malloc_statistics_t st;

  malloc_zone_statistics(NULL, &st);
  return st;
}

// Every byte depends on the address and the owner, so a block that two owners have does not stay intact.
static unsigned char pattern(const void* p, size_t i, unsigned owner) {
  return (unsigned char)(((uintptr_t)p >> 4) * 31 + i * 7 + owner * 113 + 1);
}

__attribute__((unused)) static void* fill(void* p, size_t n, unsigned owner) {
  for (size_t i = 0; i < n; i++)
    ((unsigned char*)p)[i] = pattern(p, i, owner);
  return p;
}

__attribute__((unused)) static int intact(const void* p, size_t n, unsigned owner) {
  for (size_t i = 0; i < n; i++)
    if (((const unsigned char*)p)[i] != pattern(p, i, owner))
      return 0;
  return 1;
}

__attribute__((unused)) static unsigned next_random(unsigned* x) {
  *x ^= *x << 13;
  *x ^= *x >> 17;
  *x ^= *x << 5;
  return *x;
}

// x86_64 with real threads: whether the threads below 64 have a heap cache for themselves. With SHARED_CACHES=1 in the
// environment they do not, as on a host without membarrier. Call it first in main, while there is one thread.
__attribute__((unused)) static int own_caches(void) {
#ifdef __x86_64__
  extern int heap_owned, mrun_heap_own(void);
  extern long (*mrun_direct_barrier)(long);

  if (getenv("SHARED_CACHES")) {
    mrun_direct_barrier = NULL;
    CHECK(!mrun_heap_own());
  }
  return heap_owned;
#else
  return 0;
#endif
}

// ROUNDS or another number from the environment.
__attribute__((unused)) static long setting(const char* name, long value) {
  const char* s = getenv(name);

  return s ? atol(s) : value;
}
