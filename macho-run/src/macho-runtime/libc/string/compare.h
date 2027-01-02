/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The comparison of memcmp and bcmp: the difference of the first differing bytes, as unsigned values. */
#ifndef MRUN_STRING_COMPARE_H
#define MRUN_STRING_COMPARE_H

#include "vec.h"

#ifdef SIMD
INLINE int diff16(const byte* a, const byte* b) {
  lanes m = lane_mask((vec)(GET(vec, a) != GET(vec, b)));

  if (!m)
    return 0;

  unsigned k = first_lane(m);

  return (int)a[k] - (int)b[k];
}

#ifdef __x86_64__
/* N >= 32. */
static __attribute__((unused)) AVX2 int compare_avx2(const byte* a, const byte* b, size_t n) {
  int result = 0;
  size_t i = 0;

  /* Four blocks at a time while the rest is long enough for the loop below. */
  for (; n - i >= 160; i += 128) {
    wide x = (wide)(GET(wide, a + i) != GET(wide, b + i)) | (wide)(GET(wide, a + i + 32) != GET(wide, b + i + 32));
    wide y = (wide)(GET(wide, a + i + 64) != GET(wide, b + i + 64)) |
             (wide)(GET(wide, a + i + 96) != GET(wide, b + i + 96));

    if (mask32(x | y))
      break;
  }
  for (;;) {
    unsigned mask = mask32((wide)(GET(wide, a + i) != GET(wide, b + i)));

    if (mask) {
      unsigned k = (unsigned)__builtin_ctz(mask);

      result = (int)a[i + k] - (int)b[i + k];
      break;
    }
    if (n - i == 32)
      break;
    i += n - i < 64 ? n - i - 32 : 32; /* the last block overlaps the one before */
  }
  _mm256_zeroupper();
  return result;
}
#endif

/* The difference of the first differing bytes of 64. */
INLINE int diff64(const byte* a, const byte* b) {
  /* Zero in a lane that differs. */
  vec x = (vec)(GET(vec, a) == GET(vec, b)), y = (vec)(GET(vec, a + 16) == GET(vec, b + 16));
  vec z = (vec)(GET(vec, a + 32) == GET(vec, b + 32)), w = (vec)(GET(vec, a + 48) == GET(vec, b + 48));

  if (!matches(x & y & z & w, 0))
    return 0;

  unsigned k = first_zero64(x, y, z, w);

  return (int)a[k] - (int)b[k];
}

/* N > 64, and the first 16 bytes are the same. */
INLINE int compare_blocks(const byte* a, const byte* b, size_t n) {
  for (size_t i = 16; n - i > 64; i += 64) {
    int r = diff64(a + i, b + i);

    if (r)
      return r;
  }
  return diff64(a + n - 64, b + n - 64);
}

#ifdef __x86_64__
/* N > 64, and the first 16 bytes are the same. */
static __attribute__((noinline, unused)) int compare_rest(const byte* a, const byte* b, size_t n) {
  return mrun_has_avx2() ? compare_avx2(a + 16, b + 16, n - 16) : compare_blocks(a, b, n);
}
#endif
#endif

INLINE int compare_bytes(const byte* a, const byte* b, size_t n) {
#ifdef SIMD
  if (n >= 16) {
#ifdef __aarch64__
    /* In words: the way from a vector to a condition takes longer. */
    if (n <= 32) {
      size_t at[] = {0, 8, n - 16, n - 8};

      for (unsigned j = 0; j < 4; ++j) {
        u64 x = GET(u64, a + at[j]) ^ GET(u64, b + at[j]);

        if (x) {
          size_t k = at[j] + (unsigned)__builtin_ctzll(x) / 8;

          return (int)a[k] - (int)b[k];
        }
      }
      return 0;
    }
#endif

    /* A final overlapping block stays inside the caller's range. */
    int r = diff16(a, b);

    if (r || n == 16)
      return r;
    if (n <= 32)
      return diff16(a + n - 16, b + n - 16);
    if (n <= 64) {
      vec x = (vec)(GET(vec, a + 16) == GET(vec, b + 16));
      vec y = (vec)(GET(vec, a + n - 32) == GET(vec, b + n - 32));
      vec z = (vec)(GET(vec, a + n - 16) == GET(vec, b + n - 16));

      if (!matches(x & y & z, 0))
        return 0;
      r = diff16(a + 16, b + 16);
      if (!r)
        r = diff16(a + n - 32, b + n - 32);
      return r ? r : diff16(a + n - 16, b + n - 16);
    }
#ifdef __x86_64__
    return avx2_ready() ? compare_avx2(a + 16, b + 16, n - 16) : compare_rest(a, b, n);
#else
    return compare_blocks(a, b, n);
#endif
  }
  if (n >= 8) {
    u64 x = GET(u64, a) ^ GET(u64, b);
    size_t i = 0;

    if (!x) {
      i = n - 8;
      x = GET(u64, a + i) ^ GET(u64, b + i);
    }
    if (!x)
      return 0;
    i += (unsigned)__builtin_ctzll(x) / 8;
    return (int)a[i] - (int)b[i];
  }
  if (n >= 4) {
    u32 x = GET(u32, a) ^ GET(u32, b);
    size_t i = 0;

    if (!x) {
      i = n - 4;
      x = GET(u32, a + i) ^ GET(u32, b + i);
    }
    if (!x)
      return 0;
    i += (unsigned)__builtin_ctz(x) / 8;
    return (int)a[i] - (int)b[i];
  }
#else
  for (; n >= sizeof(word); n -= sizeof(word), a += sizeof(word), b += sizeof(word)) {
    word d = word_at(a) ^ word_at(b);

    if (d) {
      size_t i = WORD_FIRST(d);

      return a[i] - b[i];
    }
  }
#endif
  for (size_t i = 0; i < n; ++i)
    if (a[i] != b[i])
      return (int)a[i] - (int)b[i];
  return 0;
}

#endif
