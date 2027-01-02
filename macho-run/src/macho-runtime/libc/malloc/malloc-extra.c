/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* reallocf of macOS. valloc and the malloc zone calls are in malloc-zone.c. */
#include <stddef.h>

extern void* realloc(void*, size_t);
extern void free(void*);

void* reallocf(void* p, size_t n) {
  void* q = realloc(p, n);

  if (!q && n)
    free(p);
  return q;
}
