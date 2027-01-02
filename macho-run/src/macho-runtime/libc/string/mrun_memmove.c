/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The copy of memmove and memcpy. Up to 128 bytes, both ends of the source are in registers before the first store.
   Larger areas are copied in blocks in the direction that the overlap allows. */
#include "../libc-shared.h"
#include "jump.h"
#include "vec.h"

#ifdef SIMD
/* Four adjacent vector reads followed by four writes let AArch64 pair them. */
INLINE void move64(byte* d, const byte* s) {
  vec a = GET(vec, s), b = GET(vec, s + 16);
  vec c = GET(vec, s + 32), e = GET(vec, s + 48);

  PUT(vec, d, a);
  PUT(vec, d + 16, b);
  PUT(vec, d + 32, c);
  PUT(vec, d + 48, e);
}

/* 65 to 128 bytes. Both ends are in registers before any overlapping write. */
INLINE void move_medium(byte* d, const byte* s, size_t n) {
  const byte* t = s + n - 64;
  byte* u = d + n - 64;
  vec a = GET(vec, s), b = GET(vec, s + 16);
  vec c = GET(vec, s + 32), e = GET(vec, s + 48);
  vec f = GET(vec, t), g = GET(vec, t + 16);
  vec h = GET(vec, t + 32), k = GET(vec, t + 48);

  PUT(vec, d, a);
  PUT(vec, d + 16, b);
  PUT(vec, d + 32, c);
  PUT(vec, d + 48, e);
  PUT(vec, u, f);
  PUT(vec, u + 16, g);
  PUT(vec, u + 32, h);
  PUT(vec, u + 48, k);
}

/* Whether a copy from S to D has to run from the end. */
INLINE int backward(const byte* d, const byte* s, size_t n) {
  uintptr_t a = (uintptr_t)d, b = (uintptr_t)s;

  return a > b && a - b < n;
}

#ifdef X86
INLINE int disjoint(const byte* d, const byte* s, size_t n) {
  uintptr_t a = (uintptr_t)d, b = (uintptr_t)s;

  return (a > b ? a - b : b - a) >= n;
}

/* Streaming stores only write full, aligned cache lines. Prefix and suffix stay cached. */
INLINE void stream_move(byte* d, const byte* s, size_t n) {
  size_t lead = (-(uintptr_t)d) & 63u;

  move_small(d, s, lead);
  d += lead;
  s += lead;
  n -= lead;
  while (n >= 64) {
    for (unsigned j = 0; j < 64; j += 16)
      _mm_stream_si128((__m128i*)(d + j), (__m128i)GET(vec, s + j));
    d += 64;
    s += 64;
    n -= 64;
  }
  _mm_sfence();
  move_small(d, s, n);
}
#endif

/* More than 128 bytes. The loop writes aligned blocks. The bytes before and after them are in registers before its first
   store and are written last. */
INLINE void move_base(byte* d, const byte* s, size_t n) {
#ifdef X86
  if (n >= NT_LIMIT && disjoint(d, s, n)) {
    stream_move(d, s, n);
    return;
  }
#endif
  if (backward(d, s, n)) {
    vec a = GET(vec, s), b = GET(vec, s + 16);
    vec c = GET(vec, s + 32), e = GET(vec, s + 48);
    vec last = GET(vec, s + n - 16);
    size_t i = n - 1 - (((uintptr_t)d + n - 1) & 15u);

    for (; i > 64; i -= 64)
      move64(d + i - 64, s + i - 64);
    PUT(vec, d, a);
    PUT(vec, d + 16, b);
    PUT(vec, d + 32, c);
    PUT(vec, d + 48, e);
    PUT(vec, d + n - 16, last);
  } else {
    const byte* t = s + n - 64;
    vec first = GET(vec, s);
    vec a = GET(vec, t), b = GET(vec, t + 16);
    vec c = GET(vec, t + 32), e = GET(vec, t + 48);
    size_t i = 16 - ((uintptr_t)d & 15u);

    for (; i < n - 64; i += 64)
      move64(d + i, s + i);
    d += n - 64;
    PUT(vec, d, a);
    PUT(vec, d + 16, b);
    PUT(vec, d + 32, c);
    PUT(vec, d + 48, e);
    PUT(vec, d + 64 - n, first);
  }
}

#ifdef __x86_64__
AVX_INLINE void move128_avx(byte* d, const byte* s) {
  wide a = GET(wide, s), b = GET(wide, s + 32);
  wide c = GET(wide, s + 64), e = GET(wide, s + 96);

  PUT(wide, d, a);
  PUT(wide, d + 32, b);
  PUT(wide, d + 64, c);
  PUT(wide, d + 96, e);
}

/* More than 128 bytes, like move_base. Returns DST. */
static AVX2 void* move_avx2(void* dst, const void* src, size_t n) {
  byte* d = dst;
  const byte* s = src;

  if (n <= 256) {
    const byte* t = s + n - 128;
    byte* u = d + n - 128;
    wide a = GET(wide, s), b = GET(wide, s + 32);
    wide c = GET(wide, s + 64), e = GET(wide, s + 96);
    wide f = GET(wide, t), g = GET(wide, t + 32);
    wide h = GET(wide, t + 64), k = GET(wide, t + 96);

    PUT(wide, d, a);
    PUT(wide, d + 32, b);
    PUT(wide, d + 64, c);
    PUT(wide, d + 96, e);
    PUT(wide, u, f);
    PUT(wide, u + 32, g);
    PUT(wide, u + 64, h);
    PUT(wide, u + 96, k);
  } else if (backward(d, s, n)) {
    wide a = GET(wide, s), b = GET(wide, s + 32);
    wide c = GET(wide, s + 64), e = GET(wide, s + 96);
    wide last = GET(wide, s + n - 32);
    size_t i = n - 1 - (((uintptr_t)d + n - 1) & 31u);

    for (; i > 128; i -= 128)
      move128_avx(d + i - 128, s + i - 128);
    PUT(wide, d, a);
    PUT(wide, d + 32, b);
    PUT(wide, d + 64, c);
    PUT(wide, d + 96, e);
    PUT(wide, d + n - 32, last);
  } else if (n < NT_LIMIT || !disjoint(d, s, n)) {
    const byte* t = s + n - 128;
    byte* u = d + n - 128;
    wide first = GET(wide, s);
    wide a = GET(wide, t), b = GET(wide, t + 32);
    wide c = GET(wide, t + 64), e = GET(wide, t + 96);
    size_t i = 32 - ((uintptr_t)d & 31u);

    for (; i < n - 128; i += 128)
      move128_avx(d + i, s + i);
    PUT(wide, u, a);
    PUT(wide, u + 32, b);
    PUT(wide, u + 64, c);
    PUT(wide, u + 96, e);
    PUT(wide, d, first);
  } else {
    size_t lead = (-(uintptr_t)d) & 63u, i = lead;

    move_small(d, s, lead);
    for (; n - i >= 64; i += 64) {
      _mm256_stream_si256((__m256i*)(d + i), (__m256i)GET(wide, s + i));
      _mm256_stream_si256((__m256i*)(d + i + 32), (__m256i)GET(wide, s + i + 32));
    }
    _mm_sfence();
    move_small(d + i, s + i, n - i);
  }
  _mm256_zeroupper();
  return dst;
}
#endif

/* More than 128 bytes. Returns DST. */
static __attribute__((noinline)) void* move_large(void* dst, const void* src, size_t n) {
#ifdef __x86_64__
  if (mrun_has_avx2())
    return move_avx2(dst, src, n);
#endif
  move_base(dst, src, n);
  return dst;
}
#endif /* SIMD */

void* mrun_memmove(void* dst, const void* src, size_t n) {
  byte* d = dst;
  const byte* s = src;

#ifdef SIMD
  if (n <= 64) {
    move_small(d, s, n);
  } else if (n <= 128) {
    move_medium(d, s, n);
  } else if (d != s) {
#ifdef __x86_64__
    if (avx2_ready())
      TAIL_CALL move_avx2(dst, src, n);
#endif
    TAIL_CALL move_large(dst, src, n);
  }
#else
  /* ARMv6: words only when both addresses have the same alignment. */
  uintptr_t a = (uintptr_t)d, b = (uintptr_t)s;

  if (d == s)
    return dst;
  if (a > b && a - b < n) {
    if (((a ^ b) & 3u) == 0) {
      while (n && ((a + n) & 3u)) {
        --n;
        d[n] = s[n];
      }
      while (n >= 4) {
        n -= 4;
        *(word*)(d + n) = *(const word*)(s + n);
      }
    }
    while (n) {
      --n;
      d[n] = s[n];
    }
  } else {
    if (((a ^ b) & 3u) == 0) {
      while (n && ((uintptr_t)d & 3u)) {
        *d++ = *s++;
        --n;
      }
      while (n >= 4) {
        *(word*)d = *(const word*)s;
        d += 4;
        s += 4;
        n -= 4;
      }
    }
    while (n) {
      *d++ = *s++;
      --n;
    }
  }
#endif
  return dst;
}
