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
