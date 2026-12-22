/* Included (-include) into the files of bsd/: the macros of the BSD kernels and C libraries that they use. */
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>

/* Darwin has no reallocarray; setmode.c grows small arrays with it. */
static inline void* bsd_reallocarray(void* p, size_t n, size_t size) {
  return n && size > SIZE_MAX / n ? 0 : realloc(p, n * size);
}
#define reallocarray bsd_reallocarray

#define CTASSERT(x) _Static_assert(x, #x)
#define _DIAGASSERT(x) assert(x)
#define __UNCONST(p) ((void *)(uintptr_t)(const void *)(p))
#define __predict_false(x) __builtin_expect((x) != 0, 0)
#define __predict_true(x) __builtin_expect((x) != 0, 1)

#define roundup2(x, y) (((x) + ((y) - 1)) & ~((y) - 1))
