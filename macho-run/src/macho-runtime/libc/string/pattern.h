/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* memset_pattern4, 8 and 16 of Darwin: the pattern repeats from offset 0 of the destination, whatever its alignment,
   and the last repetition may be cut. The pattern is read before the first store. */
#ifndef MRUN_STRING_PATTERN_H
#define MRUN_STRING_PATTERN_H

#include "set.h"

#ifdef __x86_64__
static __attribute__((unused)) AVX2 void pattern_avx2(byte* d, vec x, size_t n) {
  wide y = (wide)_mm256_broadcastsi128_si256((__m128i)x);

  while (n >= 128) {
    PUT(wide, d, y);
    PUT(wide, d + 32, y);
    PUT(wide, d + 64, y);
    PUT(wide, d + 96, y);
    n -= 128;
    d += 128;
  }
  while (n >= 32) {
    PUT(wide, d, y);
    n -= 32;
    d += 32;
  }
  if (n >= 16) {
    PUT(vec, d, x);
    d += 16;
    n -= 16;
  }
  move_small(d, (const byte*)&x, n);
  _mm256_zeroupper();
}
#endif

INLINE void pattern_fill(byte* d, const byte* pattern, size_t n, unsigned width) {
  if (!n)
    return;
#ifdef SIMD
  vec x;

  if (width == 4) {
    typedef uint32_t four __attribute__((vector_size(16)));

    x = (vec)((four){0} + GET(u32, pattern));
  } else if (width == 8) {
    typedef uint64_t two __attribute__((vector_size(16)));

    x = (vec)((two){0} + GET(u64, pattern));
  } else {
    x = GET(vec, pattern);
  }
#ifdef __x86_64__
  if (n >= 256 && mrun_has_avx2()) {
    pattern_avx2(d, x, n);
    return;
  }
#endif
  while (n >= 64) {
    fill64(d, x);
    d += 64;
    n -= 64;
  }
  while (n >= 16) {
    PUT(vec, d, x);
    d += 16;
    n -= 16;
  }
  move_small(d, (const byte*)&x, n);
#else
  byte copy[16];

  for (unsigned i = 0; i < width; ++i)
    copy[i] = pattern[i];
  for (size_t i = 0; i < n; ++i)
    d[i] = copy[i & (width - 1)];
#endif
}

#endif
