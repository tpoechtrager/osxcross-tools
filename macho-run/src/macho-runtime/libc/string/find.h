/* Finding a byte in memory: memchr, strnlen, and the searches of memmem and strstr. */
#ifndef MRUN_STRING_FIND_H
#define MRUN_STRING_FIND_H

#include "vec.h"

#ifdef __x86_64__
/* S is 32 byte aligned, N > 0. The blocks do not cross a page, and a block that starts before S + N has bytes that
   the caller may read. */
static __attribute__((unused)) AVX2 const byte* find_avx2(const byte* s, byte c, size_t n) {
  wide x = broadcast32(c);
  const byte* result = NULL;

  for (size_t i = 0;; i += 32) {
    unsigned mask = mask32((wide)(GET(wide, s + i) == x));

    if (mask) {
      size_t k = i + (unsigned)__builtin_ctz(mask);

      if (k < n)
        result = s + k;
      break;
    }
    if (n - i <= 32)
      break;
  }
  _mm256_zeroupper();
  return result;
}
#endif

/* N may be larger than the object when C is in it, as for memchr, which reads as if byte by byte. So a block is only
   read when it does not leave the page of a byte that is read: the first one is checked, the others are aligned. */
INLINE const byte* find_byte(const byte* s, byte c, size_t n) {
#ifdef SIMD
  size_t i;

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
    i = 16 - ((uintptr_t)s & 15u);
  } else {
    for (i = 0; (uintptr_t)(s + i) & 15u; ++i) {
      if (i == n)
        return NULL;
      if (s[i] == c)
        return s + i;
    }
  }
#ifdef __x86_64__
  if (i < n && n - i > 64) {
    if ((uintptr_t)(s + i) & 31u) {
      lanes m = matches(GET(vec, s + i), c);

      if (m)
        return s + i + first_lane(m);
      i += 16;
    }
    if (mrun_has_avx2())
      return find_avx2(s + i, c, n - i);
  }
#endif
  while (i < n) {
    lanes m = matches(GET(vec, s + i), c);

    if (m) {
      size_t k = i + first_lane(m);

      return k < n ? s + k : NULL;
    }
    if (n - i <= 16)
      break;
    i += 16;
  }
  return NULL;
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
  const byte* end = find_byte(s, 0, n);

  /* Not end - s: on a 32-bit target the distance may not fit into ptrdiff_t. */
  return end ? (size_t)((uintptr_t)end - (uintptr_t)s) : n;
}

#endif
