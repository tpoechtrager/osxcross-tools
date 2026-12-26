/* Finding a character in a string: strchr, strrchr and strstr. All loads are aligned, so none leaves the page of a byte
   that is read, whatever it reads before the start or past the NUL. Long strings are tested four blocks at a time. */
#ifndef MRUN_STRING_FIND_CHAR_H
#define MRUN_STRING_FIND_CHAR_H

#include "vec.h"

#ifdef __x86_64__
/* P is 32 byte aligned. */
static __attribute__((unused)) AVX2 const byte* char_avx2(const byte* p, byte c, int reverse, const byte* hit) {
  wide want = broadcast32(c);

  for (;;) {
    if (!((uintptr_t)p & 127u)) {
      for (;; p += 128) {
        wide x = GET(wide, p), y = GET(wide, p + 32), u = GET(wide, p + 64), v = GET(wide, p + 96);
        /* Zero in a lane with the NUL or C. */
        wide s = min32(min32(x, x ^ want), min32(y, y ^ want));
        wide t = min32(min32(u, u ^ want), min32(v, v ^ want));

        if (zero32(min32(s, t)))
          break;
      }
    }

    wide x = GET(wide, p);
    unsigned z = zero32(x);
    unsigned m = mask32((wide)(x == want));

    if (z | m) {
      if (z)
        m &= z ^ (z - 1); /* include the NUL itself when c is zero */
      if (m) {
        if (!reverse) {
          hit = p + (unsigned)__builtin_ctz(m);
          break;
        }
        hit = p + (31u - (unsigned)__builtin_clz(m));
      }
      if (z)
        break;
    }
    p += 32;
  }
  _mm256_zeroupper();
  return hit;
}
#endif

/* The first C in the string at P, the NUL included; with REVERSE the last one. */
INLINE const byte* find_char(const byte* p, byte c, int reverse) {
  const byte* hit = NULL;

#ifdef SIMD
  unsigned off = (uintptr_t)p & 15u;

  p = (const byte*)((uintptr_t)p - off);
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
      if (m) {
        if (!reverse)
          return p + first_lane(m);
        hit = p + last_lane(m);
      }
      if (z)
        return hit;
    }
    p += 16;
    off = 0;
#ifdef __x86_64__
    if (!((uintptr_t)p & 31u) && mrun_has_avx2())
      return char_avx2(p, c, reverse, hit);
#endif
    if (!((uintptr_t)p & 63u)) {
      vec want = splat(c);

      for (;; p += 64) {
        vec a = GET(vec, p), b = GET(vec, p + 16), d = GET(vec, p + 32), e = GET(vec, p + 48);
        /* Zero in a lane with the NUL or C. */
        vec s = min16(min16(a, a ^ want), min16(b, b ^ want));
        vec t = min16(min16(d, d ^ want), min16(e, e ^ want));

        if (matches(min16(s, t), 0))
          break;
      }
    }
  }
#else
  if (!reverse) { /* a word at a time */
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
  }
  for (;; ++p) {
    if (*p == c) {
      hit = p;
      if (!reverse)
        return hit;
    }
    if (!*p)
      return hit;
  }
#endif
}

#endif
