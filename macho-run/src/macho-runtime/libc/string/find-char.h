/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* Finding a character in a string: strchr, strrchr and strstr. Apart from the first block of find_char, all loads are
   aligned, so none leaves the page of a byte that is read, whatever it reads before the start or past the NUL. Long
   strings are tested four blocks at a time. */
#ifndef MRUN_STRING_FIND_CHAR_H
#define MRUN_STRING_FIND_CHAR_H

#include "vec.h"

#ifdef SIMD
/* Zero in a lane with the NUL or the character in WANT. */
INLINE vec char_or_end(const byte* p, vec want) {
  vec x = GET(vec, p);

  return min16(x, x ^ want);
}

#ifdef __x86_64__
AVX_INLINE wide char_or_end32(const byte* p, wide want) {
  wide x = GET(wide, p);

  return min32(x, x ^ want);
}

/* Like char_base. */
static __attribute__((unused)) AVX2 const byte* char_avx2(const byte* p, byte c) {
  wide want = broadcast32(c);
  unsigned off = (uintptr_t)p & 31u;
  unsigned m = zero32(char_or_end32(p - off, want)) >> off;

  if (!m) {
    for (p += 32 - off; (uintptr_t)p & 127u; p += 32) {
      m = zero32(char_or_end32(p, want));
      if (m)
        goto found;
    }
    for (;; p += 128) {
      wide x = char_or_end32(p, want), y = char_or_end32(p + 32, want);
      wide z = char_or_end32(p + 64, want), w = char_or_end32(p + 96, want);

      if (zero32(min32(min32(x, y), min32(z, w)))) {
        p += first_zero128(x, y, z, w);
        goto done;
      }
    }
  }
found:
  p += (unsigned)__builtin_ctz(m);
done:
  _mm256_zeroupper();
  return *p == c ? p : NULL;
}

/* P is 32 byte aligned. HIT: the last C before it. */
static __attribute__((unused)) AVX2 const byte* last_char_avx2(const byte* p, byte c, const byte* hit) {
  wide want = broadcast32(c);

  for (;;) {
    if (!((uintptr_t)p & 127u)) {
      for (;; p += 128) {
        wide x = char_or_end32(p, want), y = char_or_end32(p + 32, want);
        wide z = char_or_end32(p + 64, want), w = char_or_end32(p + 96, want);

        if (zero32(min32(min32(x, y), min32(z, w))))
          break;
      }
    }

    wide x = GET(wide, p);
    unsigned z = zero32(x);
    unsigned m = mask32((wide)(x == want));

    if (z | m) {
      if (z)
        m &= z ^ (z - 1); /* include the NUL itself when c is zero */
      if (m)
        hit = p + (31u - (unsigned)__builtin_clz(m));
      if (z)
        break;
    }
    p += 32;
  }
  _mm256_zeroupper();
  return hit;
}
#endif

/* The first C in the string at P, the NUL included. */
INLINE const byte* char_base(const byte* p, byte c) {
  vec want = splat(c);
  unsigned off = (uintptr_t)p & 15u;
  lanes m = matches(char_or_end(p - off, want), 0) & ~before_lane(off);

  if (m) {
    p = p - off + first_lane(m);
    return *p == c ? p : NULL;
  }
  for (p += 16 - off; (uintptr_t)p & 63u; p += 16) {
    m = matches(char_or_end(p, want), 0);
    if (m) {
      p += first_lane(m);
      return *p == c ? p : NULL;
    }
  }
  for (;; p += 64) {
    vec x = char_or_end(p, want), y = char_or_end(p + 16, want);
    vec z = char_or_end(p + 32, want), w = char_or_end(p + 48, want);

    if (matches(min16(min16(x, y), min16(z, w)), 0)) {
      p += first_zero64(x, y, z, w);
      return *p == c ? p : NULL;
    }
  }
}

#ifdef __x86_64__
static __attribute__((noinline, unused)) const byte* char_rest(const byte* p, byte c) {
  return mrun_has_avx2() ? char_avx2(p, c) : char_base(p, c);
}
#endif
#endif

/* The first C in the string at P, the NUL included. */
INLINE const byte* find_char(const byte* p, byte c) {
#ifdef SIMD
  if (page_left(p) >= 16) {
    lanes m = matches(char_or_end(p, splat(c)), 0);

    if (m) {
      p += first_lane(m);
      return *p == c ? p : NULL;
    }
    p += 16;
  }
#ifdef __x86_64__
  return avx2_ready() ? char_avx2(p, c) : char_rest(p, c);
#else
  return char_base(p, c);
#endif
#else
  const word k = WORD_ONES * c;

  for (; !WORD_ALIGNED(p); p++) {
    if (*p == c)
      return p;
    if (!*p)
      return NULL;
  }
  for (;; p += sizeof(word)) {
    word w = *(const word*)p, x = w ^ k;

    if (WORD_ZERO(w) | WORD_ZERO(x))
      break;
  }
  for (;; ++p) {
    if (*p == c)
      return p;
    if (!*p)
      return NULL;
  }
#endif
}

/* The last C in the string at P, the NUL included. */
INLINE const byte* find_last_char(const byte* p, byte c) {
  const byte* hit = NULL;

#ifdef SIMD
  unsigned off = (uintptr_t)p & 15u;

  p -= off;
  for (;;) {
    vec x = GET(vec, p);
    lanes z = matches(x, 0) & ~before_lane(off);
    lanes m = matches(x, c) & ~before_lane(off);

    if (z | m) {
      if (z) {
        unsigned k = first_lane(z);

        if (!c)
          return p + k;
        m &= before_lane(k);
      }
      if (m)
        hit = p + last_lane(m);
      if (z)
        return hit;
    }
    p += 16;
    off = 0;
#ifdef __x86_64__
    if (!((uintptr_t)p & 31u) && mrun_has_avx2())
      return last_char_avx2(p, c, hit);
#endif
    if (!((uintptr_t)p & 63u)) {
      vec want = splat(c);

      while (!matches(min16(min16(char_or_end(p, want), char_or_end(p + 16, want)),
                            min16(char_or_end(p + 32, want), char_or_end(p + 48, want))),
                      0))
        p += 64;
    }
  }
#else
  for (;; ++p) {
    if (*p == c)
      hit = p;
    if (!*p)
      return hit;
  }
#endif
}

#endif
