/* Included (-include) into the files of bsd/: the macros of the BSD kernels and C libraries that they use. */
#include <assert.h>

#define CTASSERT(x) _Static_assert(x, #x)
#define _DIAGASSERT(x) assert(x)
