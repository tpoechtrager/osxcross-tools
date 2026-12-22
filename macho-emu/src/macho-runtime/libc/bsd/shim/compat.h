/* Included (-include) into the files of bsd/: the macros of the BSD kernels and C libraries that they use. */
#include <assert.h>
#include <stdint.h>

#define CTASSERT(x) _Static_assert(x, #x)
#define _DIAGASSERT(x) assert(x)
#define __UNCONST(p) ((void *)(uintptr_t)(const void *)(p))
#define __predict_false(x) __builtin_expect((x) != 0, 0)
#define __predict_true(x) __builtin_expect((x) != 0, 1)
