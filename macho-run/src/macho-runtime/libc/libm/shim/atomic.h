/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* Stand-in for the atomic.h of musl, which fma.c includes for a_clz_64. */
#include <stdint.h>

static inline int a_clz_64(uint64_t x) {
  return __builtin_clzll(x);
}
