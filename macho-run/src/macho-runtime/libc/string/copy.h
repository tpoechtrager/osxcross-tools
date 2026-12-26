/* Copying a string up to its NUL: strcpy, stpcpy and strncpy. The vector code reads up to 15 bytes past the NUL (with
   AVX2 up to 31), but never past the page of the NUL: the blocks are aligned, or checked against the page. */
#ifndef MRUN_STRING_COPY_H
#define MRUN_STRING_COPY_H

#include "vec.h"

#ifdef SIMD
/* Copies the block of 16 bytes at S, up to its NUL; returns the number of bytes before the NUL, or 16. */
INLINE unsigned copy16(char* d, const char* s) {
  vec v = GET(vec, s);
  unsigned k = zero_index(v);

  if (k == 16)
    PUT(vec, d, v);
  else
    move_small((byte*)d, (const byte*)s, k + 1);
  return k;
}

#ifdef __x86_64__
/* S + i is 32 byte aligned. Returns the number of nonzero bytes copied, at most N. */
static __attribute__((unused)) AVX2 size_t copy_avx2(char* d, const char* s, size_t n) {
  size_t i = 0;

  while (n - i >= 32) {
    wide v = GET(wide, s + i);
    unsigned mask = zero32(v);

    if (mask) {
      unsigned k = (unsigned)__builtin_ctz(mask);

      move_small((byte*)d + i, (const byte*)s + i, k + 1);
      i += k;
      goto done;
    }
    PUT(wide, d + i, v);
    i += 32;
  }
  while (i < n) {
    char c = s[i];

    d[i] = c;
    if (!c)
      break;
    ++i;
  }
done:
  _mm256_zeroupper();
  return i;
}
#endif
#endif

/* Copies the string S to D, at most N bytes, including the NUL if it is among them. Returns the length of S, at most
   N. */
INLINE size_t copy_string(char* d, const char* s, size_t n) {
  size_t i = 0;

#ifdef SIMD
  if (n && page_left(s) >= 16) {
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
    i = 16 - ((uintptr_t)s & 15u);
  } else {
    for (; (uintptr_t)(s + i) & 15u; ++i) {
      if (i == n || !(d[i] = s[i]))
        return i;
    }
  }
#ifdef __x86_64__
  if (n - i >= 32 && ((uintptr_t)(s + i) & 31u)) {
    unsigned k = copy16(d + i, s + i);

    if (k < 16)
      return i + k;
    i += 16;
  }
  if (n - i >= 32 && mrun_has_avx2())
    return i + copy_avx2(d + i, s + i, n - i);
#endif
  while (n - i >= 16) {
    unsigned k = copy16(d + i, s + i);

    if (k < 16)
      return i + k;
    i += 16;
  }
#endif
  while (i < n) {
    char c = s[i];

    d[i] = c;
    if (!c)
      break;
    ++i;
  }
  return i;
}

#endif
