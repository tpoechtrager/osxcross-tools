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

/* More than 128 bytes. Whole blocks are copied in address order; only the last 65 to 128 bytes use overlapping
   accesses, after the loop has stopped. */
static __attribute__((unused)) void move_base(byte* d, const byte* s, size_t n) {
#ifdef X86
  if (n >= NT_LIMIT && disjoint(d, s, n)) {
    stream_move(d, s, n);
    return;
  }
#endif
  if (backward(d, s, n)) {
    if (n > 256) {
      size_t tail = ((uintptr_t)d + n) & 15u;

      n -= tail;
      move_small(d + n, s + n, tail);
    }
    while (n > 128) {
      n -= 64;
      move64(d + n, s + n);
    }
  } else {
    if (n > 256) {
      size_t head = (-(uintptr_t)d) & 15u;

      move_small(d, s, head);
      d += head;
      s += head;
      n -= head;
    }
    while (n > 128) {
      move64(d, s);
      d += 64;
      s += 64;
      n -= 64;
    }
  }
  move_medium(d, s, n);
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

/* More than 128 bytes. */
static __attribute__((unused)) AVX2 void move_avx2(byte* d, const byte* s, size_t n) {
  if (n >= NT_LIMIT && disjoint(d, s, n)) {
    size_t lead = (-(uintptr_t)d) & 63u;

    move_small(d, s, lead);
    d += lead;
    s += lead;
    n -= lead;
    while (n >= 64) {
      _mm256_stream_si256((__m256i*)d, (__m256i)GET(wide, s));
      _mm256_stream_si256((__m256i*)(d + 32), (__m256i)GET(wide, s + 32));
      d += 64;
      s += 64;
      n -= 64;
    }
    _mm_sfence();
    move_small(d, s, n);
  } else {
    if (n > 256) {
      if (backward(d, s, n)) {
        size_t tail = ((uintptr_t)d + n) & 31u;

        n -= tail;
        move_small(d + n, s + n, tail);
        while (n > 256) {
          n -= 128;
          move128_avx(d + n, s + n);
        }
      } else {
        size_t head = (-(uintptr_t)d) & 31u;

        move_small(d, s, head);
        d += head;
        s += head;
        n -= head;
        while (n > 256) {
          move128_avx(d, s);
          d += 128;
          s += 128;
          n -= 128;
        }
      }
    }
    /* 129 to 256 bytes remain. Snapshot both ends before storing. */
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
  }
  _mm256_zeroupper();
}
#endif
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
    if (mrun_has_avx2())
      move_avx2(d, s, n);
    else
#endif
      move_base(d, s, n);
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
