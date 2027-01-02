/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The comparison of strcmp and strncmp: the difference of the first differing bytes, at most N of them. The vector code
   reads up to 31 bytes past a NUL or a difference, but no byte past N or the end of the page of one of the strings: the
   last block before such a limit ends at it and overlaps the block before. */
#ifndef MRUN_STRING_STRING_COMPARE_H
#define MRUN_STRING_STRING_COMPARE_H

#include "vec.h"

#ifdef SIMD
/* The lanes where the strings differ or end. */
INLINE lanes end_lanes(const byte* a, const byte* b) {
  vec x = GET(vec, a);

  return lane_mask((vec)((x != GET(vec, b)) | (x == (vec){0})));
}

INLINE int diff_at(const byte* a, const byte* b, size_t i) {
  return (int)a[i] - (int)b[i];
}

/* The bytes that may be read of both strings, at most N. */
INLINE size_t readable(const byte* a, const byte* b, size_t n) {
  size_t x = page_left(a), y = page_left(b);

  if (y < x)
    x = y;
  return n < x ? n : x;
}

/* The 16 bytes before A and B are the same and without a NUL. */
INLINE int string_diff_base(const byte* a, const byte* b, size_t n) {
  for (;;) {
    size_t limit = readable(a, b, n), i = 0;

    for (; i < 48 && limit - i >= 16; i += 16) {
      lanes m = end_lanes(a + i, b + i);

      if (m)
        return diff_at(a + i, b + i, first_lane(m));
    }
    for (; limit - i >= 64; i += 64) {
      const byte *p = a + i, *q = b + i;
      vec x = GET(vec, p), y = GET(vec, p + 16);
      vec z = GET(vec, p + 32), w = GET(vec, p + 48);

      /* Zero in a lane where the strings differ or end. */
      x &= (vec)(x == GET(vec, q));
      y &= (vec)(y == GET(vec, q + 16));
      z &= (vec)(z == GET(vec, q + 32));
      w &= (vec)(w == GET(vec, q + 48));
      if (matches(min16(min16(x, y), min16(z, w)), 0))
        return diff_at(p, q, first_zero64(x, y, z, w));
    }
    for (; limit - i >= 16; i += 16) {
      lanes m = end_lanes(a + i, b + i);

      if (m)
        return diff_at(a + i, b + i, first_lane(m));
    }
    if (i < limit) {
      i = limit - 16;

      lanes m = end_lanes(a + i, b + i);

      if (m)
        return diff_at(a + i, b + i, first_lane(m));
    }
    n -= limit;
    if (!n)
      return 0;
    a += limit;
    b += limit;
  }
}

#ifdef __x86_64__
AVX_INLINE unsigned end_lanes32(const byte* a, const byte* b) {
  wide x = GET(wide, a);

  return mask32((wide)((x != GET(wide, b)) | (x == (wide){0})));
}

/* Like string_diff_base. */
static __attribute__((unused)) AVX2 int string_diff_avx2(const byte* a, const byte* b, size_t n) {
  int result = 0;

  for (;;) {
    size_t limit = readable(a, b, n), i = 0;
    unsigned m;

    for (; i < 96 && limit - i >= 32; i += 32) {
      m = end_lanes32(a + i, b + i);
      if (m)
        goto found;
    }
    for (; limit - i >= 128; i += 128) {
      const byte *p = a + i, *q = b + i;
      wide x = GET(wide, p), y = GET(wide, p + 32);
      wide z = GET(wide, p + 64), w = GET(wide, p + 96);

      x &= (wide)(x == GET(wide, q));
      y &= (wide)(y == GET(wide, q + 32));
      z &= (wide)(z == GET(wide, q + 64));
      w &= (wide)(w == GET(wide, q + 96));
      if (zero32(min32(min32(x, y), min32(z, w)))) {
        result = diff_at(p, q, first_zero128(x, y, z, w));
        goto done;
      }
    }
    for (; limit - i >= 32; i += 32) {
      m = end_lanes32(a + i, b + i);
      if (m)
        goto found;
    }
    if (limit - i >= 16) {
      m = end_lanes(a + i, b + i);
      if (m)
        goto found;
    }
    if (i < limit) {
      i = limit - 16;
      m = end_lanes(a + i, b + i);
      if (m)
        goto found;
    }
    n -= limit;
    if (!n)
      break;
    a += limit;
    b += limit;
    continue;
  found:
    result = diff_at(a + i, b + i, (unsigned)__builtin_ctz(m));
    break;
  }
done:
  _mm256_zeroupper();
  return result;
}
#endif

/* Behind the first 16 bytes, which are the same and without a NUL. */
static __attribute__((noinline, unused)) int string_diff_rest(const byte* a, const byte* b, size_t n) {
#ifdef __x86_64__
  if (mrun_has_avx2())
    return string_diff_avx2(a, b, n);
#endif
  return string_diff_base(a, b, n);
}

/* From the start, where a block of 16 bytes could cross into another page. */
static __attribute__((noinline, unused)) int string_diff_start(const byte* a, const byte* b, size_t n) {
  for (unsigned i = 0; i < 16; ++i) {
    if (i == n)
      return 0;
    if (a[i] != b[i] || !a[i])
      return diff_at(a, b, i);
  }
  return n == 16 ? 0 : string_diff_rest(a + 16, b + 16, n - 16);
}
#endif

INLINE int string_diff(const byte* a, const byte* b, size_t n) {
#ifdef SIMD
  if (!n)
    return 0;
  /* Two rare branches; as one condition, Clang computes both sides first. */
  if (__builtin_expect(page_left(a) < 16, 0))
    return string_diff_start(a, b, n);
  if (__builtin_expect(page_left(b) < 16, 0))
    return string_diff_start(a, b, n);

  lanes m = end_lanes(a, b);

  if (m) {
    unsigned k = first_lane(m);

    return k < n ? diff_at(a, b, k) : 0;
  }
  if (n <= 16)
    return 0;
  if (n <= 32 && page_left(a + n - 16) >= 16 && page_left(b + n - 16) >= 16) {
    a += n - 16;
    b += n - 16;
    m = end_lanes(a, b);
    return m ? diff_at(a, b, first_lane(m)) : 0;
  }
#ifdef __x86_64__
  if (avx2_ready())
    return string_diff_avx2(a + 16, b + 16, n - 16);
#endif
  return string_diff_rest(a + 16, b + 16, n - 16);
#else
  for (; n >= sizeof(word) && WORD_IN_PAGE(a) && WORD_IN_PAGE(b); n -= sizeof(word)) {
    word w = word_at(a);

    if (w != word_at(b) || WORD_ZERO(w))
      break;
    a += sizeof(word), b += sizeof(word);
  }
  for (; n; ++a, ++b, --n)
    if (*a != *b || !*a)
      return (int)*a - (int)*b;
  return 0;
#endif
}

#endif
