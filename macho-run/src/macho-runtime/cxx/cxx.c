/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* What libsupc++ needs besides the C library: __cxa_atexit, posix_memalign and the rest of the
   pthread functions, for one thread. */
#include <stddef.h>
void* __dso_handle;
extern int atexit(void (*)(void));
extern void* malloc(size_t);
extern void abort(void);
extern void free(void*);
#include "cxa-atexit.h"
extern void* mrun_aligned(size_t, size_t);

extern int* __error(void);

void* aligned_alloc(size_t align, size_t size) {
  if (align < sizeof(void*) || (align & (align - 1)) || size % align) { /* macOS: a power of two of at least this */
    *__error() = 22; /* EINVAL */
    return 0;
  }
  return mrun_aligned(align, size);
}

int posix_memalign(void** p, size_t align, size_t size) {
  if (align < sizeof(void*) || (align & (align - 1)))
    return 22;
  void* q = mrun_aligned(align, size);

  if (!q)
    return 12;
  *p = q;
  return 0;
}

/* operator delete (void *, size_t, std::nothrow_t const &) of libitm's alloc_cpp.o.  libsupc++
   of this build does not define it.  The name is the Itanium mangling with size_t = unsigned long. */
void _ZdlPvmRKSt9nothrow_t(void* p, unsigned long n, const void* t) {
  (void)n;
  (void)t;
  free(p);
}
