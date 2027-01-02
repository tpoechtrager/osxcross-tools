/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* Finding a byte in memory: memchr, strnlen, and the searches of memmem and strstr. */
#ifndef MRUN_STRING_FIND_H
#define MRUN_STRING_FIND_H

#include "vec.h"

#ifdef SIMD
INLINE size_t smaller(size_t a, size_t b) {
  return a < b ? a : b;
}

#ifdef __x86_64__
/* Like find_index_base. */
AVX_INLINE size_t find_index_avx2(const byte* s, byte c, size_t n) {
  wide want = broadcast32(c);
  unsigned off = (uintptr_t)s & 31u;
  unsigned m = mask32((wide)(GET(wide, s - off) == want)) >> off;

  if (m)
    return smaller((unsigned)__builtin_ctz(m), n);

  size_t i = 32 - off;
  size_t single = smaller(i + (-(uintptr_t)(s + i) & 127u), n);

  for (; i < single; i += 32) {
    m = mask32((wide)(GET(wide, s + i) == want));
    if (m)
      return smaller(i + (unsigned)__builtin_ctz(m), n);
  }
  for (; i < n; i += 128) {
    const byte* p = s + i;
    wide x = GET(wide, p) ^ want, y = GET(wide, p + 32) ^ want;
    wide z = GET(wide, p + 64) ^ want, w = GET(wide, p + 96) ^ want;

    if (zero32(min32(min32(x, y), min32(z, w))))
      return smaller(i + first_zero128(x, y, z, w), n);
  }
  return n;
}

static __attribute__((unused)) AVX2 const byte* find_avx2(const byte* s, byte c, size_t n) {
  size_t k = find_index_avx2(s, c, n);

  _mm256_zeroupper();
  return k < n ? s + k : NULL;
}

/* DONE plus the length of S, at most N. */
static __attribute__((unused)) AVX2 size_t bounded_avx2(const byte* s, size_t n, size_t done) {
  size_t k = find_index_avx2(s, 0, n);

  _mm256_zeroupper();
  return done + k;
}
#endif

/* The index of the first C in the N bytes at S, or N. N > 0. The blocks and groups of blocks are aligned, and only read
   when they have a byte that the caller may read, so they do not leave its page. */
INLINE size_t find_index_base(const byte* s, byte c, size_t n) {
  unsigned off = (uintptr_t)s & 15u;
  lanes m = matches(GET(vec, s - off), c) & ~before_lane(off);

  if (m)
    return smaller(first_lane(m) - off, n);

  size_t i = 16 - off;
  size_t single = smaller(i + (-(uintptr_t)(s + i) & 63u), n);

  for (; i < single; i += 16) {
    m = matches(GET(vec, s + i), c);
    if (m)
      return smaller(i + first_lane(m), n);
  }
  for (; i < n; i += 64) {
    const byte* p = s + i;
    vec want = splat(c);
    vec x = GET(vec, p) ^ want, y = GET(vec, p + 16) ^ want;
    vec z = GET(vec, p + 32) ^ want, w = GET(vec, p + 48) ^ want;

    if (matches(min16(min16(x, y), min16(z, w)), 0))
      return smaller(i + first_zero64(x, y, z, w), n);
  }
  return n;
}

#ifdef __x86_64__
static __attribute__((noinline, unused)) const byte* find_rest(const byte* s, byte c, size_t n) {
  if (mrun_has_avx2())
    return find_avx2(s, c, n);

  size_t k = find_index_base(s, c, n);

  return k < n ? s + k : NULL;
}

static __attribute__((noinline, unused)) size_t bounded_rest(const byte* s, size_t n, size_t done) {
  return mrun_has_avx2() ? bounded_avx2(s, n, done) : done + find_index_base(s, 0, n);
}
#endif
#endif

/* N may be larger than the object when C is in it, as for memchr, which reads as if byte by byte. */
INLINE const byte* find_byte(const byte* s, byte c, size_t n) {
#ifdef SIMD
  if (!n)
    return NULL;
  if (page_left(s) >= 16) {
    lanes m = matches(GET(vec, s), c);

    if (m) {
      unsigned k = first_lane(m);

      return k < n ? s + k : NULL;
    }
    if (n <= 16)
      return NULL;
    s += 16;
    n -= 16;
  }
#ifdef __x86_64__
  return avx2_ready() ? find_avx2(s, c, n) : find_rest(s, c, n);
#else
  size_t k = find_index_base(s, c, n);

  return k < n ? s + k : NULL;
#endif
#else
  const word k = WORD_ONES * c;

  for (; n && !WORD_ALIGNED(s); n--, s++)
    if (*s == c)
      return s;
  for (; n >= sizeof(word); n -= sizeof(word), s += sizeof(word)) {
    word w = *(const word*)s ^ k, z = WORD_ZERO(w);

    if (z)
      return s + WORD_FIRST(z);
  }
  for (; n; n--, s++)
    if (*s == c)
      return s;
  return NULL;
#endif
}

/* The length of S, at most N. */
INLINE size_t bounded_length(const byte* s, size_t n) {
#ifdef SIMD
  size_t done = 0;

  if (!n)
    return 0;
  if (page_left(s) >= 16) {
    lanes m = matches(GET(vec, s), 0);

    if (m)
      return smaller(first_lane(m), n);
    if (n <= 16)
      return n;
    s += 16;
    n -= 16;
    done = 16;
  }
#ifdef __x86_64__
  return avx2_ready() ? bounded_avx2(s, n, done) : bounded_rest(s, n, done);
#else
  return done + find_index_base(s, 0, n);
#endif
#else
  const byte* end = find_byte(s, 0, n);

  /* Not end - s: on a 32-bit target the distance may not fit into ptrdiff_t. */
  return end ? (size_t)((uintptr_t)end - (uintptr_t)s) : n;
#endif
}

#endif
