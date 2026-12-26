/* The comparison of strcmp and strncmp: the difference of the first differing bytes, at most N of them. The bytes of
   each string are only read up to its NUL or the end of the page, whatever the alignment of the two. */
#ifndef MRUN_STRING_STRING_COMPARE_H
#define MRUN_STRING_STRING_COMPARE_H

#include "vec.h"

#ifdef __x86_64__
/* N > 0. */
static __attribute__((unused)) AVX2 int string_diff_avx2(const byte* a, const byte* b, size_t n) {
  int result = 0;

  for (;;) {
    if (page_left(a) >= 32 && page_left(b) >= 32) {
      wide x = GET(wide, a), y = GET(wide, b);
      unsigned m = mask32((wide)((x != y) | (x == (wide){0})));

      if (m) {
        unsigned k = (unsigned)__builtin_ctz(m);

        if (k < n)
          result = (int)a[k] - (int)b[k];
        break;
      }
      if (n <= 32)
        break;
      a += 32;
      b += 32;
      n -= 32;
    } else {
      result = (int)*a - (int)*b;
      if (result || !*a || !--n)
        break;
      ++a;
      ++b;
    }
  }
  _mm256_zeroupper();
  return result;
}
#endif

static __attribute__((noinline, unused)) int string_diff_rest(const byte* a, const byte* b, size_t n) {
#ifndef SIMD
  for (; n >= sizeof(word) && WORD_IN_PAGE(a) && WORD_IN_PAGE(b); n -= sizeof(word)) {
    word w = word_at(a);

    if (w != word_at(b) || WORD_ZERO(w))
      break;
    a += sizeof(word), b += sizeof(word);
  }
#endif
  while (n) {
#ifdef SIMD
    if (page_left(a) >= 16 && page_left(b) >= 16) {
      vec x = GET(vec, a), y = GET(vec, b);
      lanes m = lane_mask((vec)((x != y) | (x == (vec){0})));

      if (m) {
        unsigned k = first_lane(m);

        return k < n ? (int)a[k] - (int)b[k] : 0;
      }
      if (n <= 16)
        return 0;
      a += 16;
      b += 16;
      n -= 16;
#ifdef __x86_64__
      if (mrun_has_avx2())
        return string_diff_avx2(a, b, n);
#endif
      continue;
    }
#endif
    int diff = (int)*a - (int)*b;

    if (diff || !*a)
      return diff;
    ++a;
    ++b;
    --n;
  }
  return 0;
}

/* Most strings differ or end in their first block: that case is a leaf, without the frame of the loop. */
INLINE int string_diff(const byte* a, const byte* b, size_t n) {
#ifdef SIMD
  if (n && page_left(a) >= 16 && page_left(b) >= 16) {
    vec x = GET(vec, a), y = GET(vec, b);
    lanes m = lane_mask((vec)((x != y) | (x == (vec){0})));

    if (m) {
      unsigned k = first_lane(m);

      return k < n ? (int)a[k] - (int)b[k] : 0;
    }
    if (n <= 16)
      return 0;
    a += 16;
    b += 16;
    n -= 16;
  }
#endif
  return string_diff_rest(a, b, n);
}

#endif
