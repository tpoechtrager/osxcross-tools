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
#endif

INLINE int compare_bytes(const byte* a, const byte* b, size_t n) {
#ifdef SIMD
  if (n >= 16) {
    /* A final overlapping block stays inside the caller's range. */
    int r = diff16(a, b);

    if (r || n == 16)
      return r;
#ifdef __x86_64__
    if (n >= 80 && mrun_has_avx2())
      return compare_avx2(a + 16, b + 16, n - 16);
#endif
    size_t i = 16;

    for (; n - i >= 80; i += 64) {
      vec x = (vec)(GET(vec, a + i) != GET(vec, b + i)) | (vec)(GET(vec, a + i + 16) != GET(vec, b + i + 16));
      vec y = (vec)(GET(vec, a + i + 32) != GET(vec, b + i + 32)) | (vec)(GET(vec, a + i + 48) != GET(vec, b + i + 48));

      if (lane_mask(x | y))
        break;
    }
    for (; i < n - 16; i += 16) {
      r = diff16(a + i, b + i);
      if (r)
        return r;
    }
    return diff16(a + n - 16, b + n - 16);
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
