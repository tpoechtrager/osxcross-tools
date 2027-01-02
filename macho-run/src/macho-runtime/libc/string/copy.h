/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* Copying a string up to its NUL: strcpy, stpcpy and strncpy. The vector code reads past the NUL, but not past its page:
   the blocks and groups of blocks are aligned, or checked against the page. It writes no byte behind the NUL or the
   limit: the last block ends there and overlaps the block before. */
#ifndef MRUN_STRING_COPY_H
#define MRUN_STRING_COPY_H

#include "vec.h"

#ifdef SIMD
/* The end of the copy, with its NUL at index K, or at N if K >= N. At least 16 bytes before it are copied. */
INLINE size_t copy_end(char* d, const char* s, size_t k, size_t n) {
  size_t end = k < n ? k + 1 : n;

  PUT(vec, d + end - 16, GET(vec, s + end - 16));
  return k < n ? k : n;
}

/* Copies S to D, at most N bytes if BOUNDED. Returns the index of the NUL, or N. The first I bytes are copied and have no
   NUL; I >= 16, N > I, and S + I is 16 byte aligned. */
INLINE size_t copy_base(char* d, const char* s, size_t i, size_t n, int bounded) {
  for (; (uintptr_t)(s + i) & 63u; i += 16) {
    vec v = GET(vec, s + i);
    unsigned k = zero_index(v);

    if (k < 16 || (bounded && n - i <= 16))
      return copy_end(d, s, i + k, n);
    PUT(vec, d + i, v);
  }
  for (;; i += 64) {
    vec x = GET(vec, s + i), y = GET(vec, s + i + 16);
    vec z = GET(vec, s + i + 32), w = GET(vec, s + i + 48);
    int last = matches(min16(min16(x, y), min16(z, w)), 0) != 0;

    if (last || (bounded && n - i <= 64)) {
      size_t k = i + (last ? first_zero64(x, y, z, w) : 64);
      size_t end = k < n ? k : n;

      for (; end - i >= 16; i += 16)
        PUT(vec, d + i, GET(vec, s + i));
      return copy_end(d, s, k, n);
    }
    PUT(vec, d + i, x);
    PUT(vec, d + i + 16, y);
    PUT(vec, d + i + 32, z);
    PUT(vec, d + i + 48, w);
  }
}

#ifdef __x86_64__
/* Like copy_end, for a last block of up to 32 bytes. */
AVX_INLINE size_t copy_end32(char* d, const char* s, size_t k, size_t n) {
  size_t end = k < n ? k + 1 : n;

  if (end < 32)
    return copy_end(d, s, k, n);
  PUT(wide, d + end - 32, GET(wide, s + end - 32));
  return k < n ? k : n;
}

/* Like copy_base. */
AVX_INLINE size_t copy_blocks32(char* d, const char* s, size_t i, size_t n, int bounded) {
  if ((uintptr_t)(s + i) & 16u) {
    vec v = GET(vec, s + i);
    unsigned k = zero_index(v);

    if (k < 16 || (bounded && n - i <= 16))
      return copy_end(d, s, i + k, n);
    PUT(vec, d + i, v);
    i += 16;
  }
  for (; (uintptr_t)(s + i) & 127u; i += 32) {
    wide v = GET(wide, s + i);

    unsigned m = zero32(v);
    if (m || (bounded && n - i <= 32))
      return copy_end32(d, s, m ? i + (unsigned)__builtin_ctz(m) : n, n);
    PUT(wide, d + i, v);
  }
  for (;; i += 128) {
    wide x = GET(wide, s + i), y = GET(wide, s + i + 32);
    wide z = GET(wide, s + i + 64), w = GET(wide, s + i + 96);
    int last = zero32(min32(min32(x, y), min32(z, w))) != 0;

    if (last || (bounded && n - i <= 128)) {
      size_t k = last ? i + first_zero128(x, y, z, w) : n;
      size_t end = k < n ? k : n;

      for (; end - i >= 32; i += 32)
        PUT(wide, d + i, GET(wide, s + i));
      return copy_end32(d, s, k, n);
    }
    PUT(wide, d + i, x);
    PUT(wide, d + i + 32, y);
    PUT(wide, d + i + 64, z);
    PUT(wide, d + i + 96, w);
  }
}

static __attribute__((unused)) AVX2 size_t copy_avx2(char* d, const char* s, size_t i, size_t n) {
  size_t k = copy_blocks32(d, s, i, n, 1);

  _mm256_zeroupper();
  return k;
}

/* Copies the rest of S, as copy_base. Returns the address of the NUL in D if END is set, else D. */
static __attribute__((unused)) AVX2 char* copy_all_avx2(char* d, const char* s, size_t i, int end) {
  size_t k = copy_blocks32(d, s, i, SIZE_MAX, 0);

  _mm256_zeroupper();
  return end ? d + k : d;
}
#endif

static __attribute__((noinline, unused)) char* copy_all_rest(char* d, const char* s, size_t i, int end) {
#ifdef __x86_64__
  if (mrun_has_avx2())
    return copy_all_avx2(d, s, i, end);
#endif
  size_t k = copy_base(d, s, i, SIZE_MAX, 0);

  return end ? d + k : d;
}

/* The rest of S, at most N bytes, as copy_base. */
static __attribute__((noinline, unused)) size_t copy_rest(char* d, const char* s, size_t i, size_t n) {
#ifdef __x86_64__
  if (mrun_has_avx2())
    return copy_avx2(d, s, i, n);
#endif
  return copy_base(d, s, i, n, 1);
}

/* Copies the start of S, at most N bytes. Returns the index of the NUL, or N. If there is more to copy, *REST is the
   number of bytes copied, as copy_base needs it. */
INLINE size_t copy_start(char* d, const char* s, size_t n, size_t* rest) {
  size_t i = 16 - ((uintptr_t)s & 15u);

  *rest = 0;
  if (!n)
    return 0;
  if (page_left(s) >= 16) {
    vec v = GET(vec, s);
    unsigned k = zero_index(v);

    if (k < 16 && k < n) {
      move_small((byte*)d, (const byte*)s, k + 1);
      return k;
    }
    if (n <= 16) {
      move_small((byte*)d, (const byte*)s, n);
      return n;
    }
    PUT(vec, d, v);
  } else {
    for (size_t j = 0; j < 16; ++j)
      if (j == n || !(d[j] = s[j]))
        return j;
    if (n == 16)
      return n;
  }

  vec v = GET(vec, s + i);
  unsigned k = zero_index(v);

  if (k < 16 || n - i <= 16)
    return copy_end(d, s, i + k, n);
  PUT(vec, d + i, v);
  *rest = i + 16;
  return 0;
}
#endif

/* Copies the string S to D, at most N bytes, including the NUL if it is among them. Returns the length of S, at most
   N. */
INLINE size_t copy_string(char* d, const char* s, size_t n) {
#ifdef SIMD
  size_t i, k = copy_start(d, s, n, &i);

  if (!i)
    return k;
#ifdef __x86_64__
  if (avx2_ready())
    return copy_avx2(d, s, i, n);
#endif
  return copy_rest(d, s, i, n);
#else
  size_t i = 0;

  while (i < n) {
    char c = s[i];

    d[i] = c;
    if (!c)
      break;
    ++i;
  }
  return i;
#endif
}

/* Copies the string S to D. Returns the address of the NUL in D if END is set, else D. */
INLINE char* copy_all(char* d, const char* s, int end) {
#ifdef SIMD
  size_t i, k = copy_start(d, s, SIZE_MAX, &i);

  if (!i)
    return end ? d + k : d;
#ifdef __x86_64__
  if (avx2_ready())
    return copy_all_avx2(d, s, i, end);
#endif
  return copy_all_rest(d, s, i, end);
#else
  size_t k = copy_string(d, s, SIZE_MAX);

  return end ? d + k : d;
#endif
}

#endif
