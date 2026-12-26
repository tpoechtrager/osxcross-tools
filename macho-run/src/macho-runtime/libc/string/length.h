/* The length of a string without a bound: strlen, and the needle of strstr. */
#ifndef MRUN_STRING_LENGTH_H
#define MRUN_STRING_LENGTH_H

#include "vec.h"

#ifdef SIMD
#ifdef __x86_64__
/* S is 32 byte aligned. A group of 128 bytes that is 128 byte aligned does not cross a page: the group is tested as
   a whole, then the byte is located. */
static __attribute__((unused)) AVX2 size_t length_avx2(const byte* s) {
  size_t i = 0;

  while ((uintptr_t)(s + i) & 127u) {
    unsigned m = zero32(GET(wide, s + i));

    if (m) {
      i += (unsigned)__builtin_ctz(m);
      goto done;
    }
    i += 32;
  }
  for (;; i += 128) {
    const byte* p = s + i;
    wide a = GET(wide, p), b = GET(wide, p + 32);
    wide c = GET(wide, p + 64), d = GET(wide, p + 96);

    if (!zero32(min32(min32(a, b), min32(c, d))))
      continue;

    unsigned m = zero32(a);

    if (!m) {
      m = zero32(b);
      i += 32;
    }
    if (!m) {
      m = zero32(c);
      i += 32;
    }
    if (!m) {
      m = zero32(d);
      i += 32;
    }
    i += (unsigned)__builtin_ctz(m);
    break;
  }
done:
  _mm256_zeroupper();
  return i;
}
#endif
#endif

INLINE size_t string_length(const byte* s) {
  size_t i = 0;

#ifdef SIMD
  if (page_left(s) < 16) {
    while ((uintptr_t)(s + i) & 15u) {
      if (!s[i])
        return i;
      ++i;
    }
  } else {
    unsigned k = zero_index(GET(vec, s));

    if (k < 16)
      return k;
    i = 16 - ((uintptr_t)s & 15u);
  }
#ifdef __x86_64__
  if ((uintptr_t)(s + i) & 31u) {
    unsigned k = zero_index(GET(vec, s + i));

    if (k < 16)
      return i + k;
    i += 16;
  }
  if (mrun_has_avx2())
    return i + length_avx2(s + i);
#endif
  while ((uintptr_t)(s + i) & 63u) {
    unsigned k = zero_index(GET(vec, s + i));

    if (k < 16)
      return i + k;
    i += 16;
  }
  for (;; i += 64) {
    const byte* p = s + i;
    vec a = GET(vec, p), b = GET(vec, p + 16);
    vec c = GET(vec, p + 32), d = GET(vec, p + 48);

    if (!matches(min16(min16(a, b), min16(c, d)), 0))
      continue;

    unsigned k = zero_index(a);

    if (k < 16)
      return i + k;
    k = zero_index(b);
    if (k < 16)
      return i + 16 + k;
    k = zero_index(c);
    if (k < 16)
      return i + 32 + k;
    return i + 48 + zero_index(d);
  }
#else
  word z;

  for (; !WORD_ALIGNED(s + i); i++)
    if (!s[i])
      return i;
  while (!(z = WORD_ZERO(*(const word*)(s + i))))
    i += sizeof(word);
  return i + WORD_FIRST(z);
#endif
}

#endif
