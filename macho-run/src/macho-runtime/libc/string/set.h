/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* Filling memory with one byte: memset, and the padding of strncpy. */
#ifndef MRUN_STRING_SET_H
#define MRUN_STRING_SET_H

#include "vec.h"

#ifdef SIMD
INLINE void set_small(byte* d, byte c, size_t n) {
  if (n <= 16) {
    if (n >= 8) {
      u64 a = (u64)c * 0x0101010101010101ULL;

      PUT(u64, d, a);
      PUT(u64, d + n - 8, a);
    } else if (n >= 4) {
      u32 a = (u32)c * 0x01010101u;

      PUT(u32, d, a);
      PUT(u32, d + n - 4, a);
    } else if (n >= 2) {
      PUT(u16, d, (u16)(c * 0x0101u));
      d[n - 1] = c;
    } else if (n) {
      *d = c;
    }
  } else {
    vec x = splat(c);

    PUT(vec, d, x);
    if (n > 32) {
      PUT(vec, d + 16, x);
      PUT(vec, d + n - 32, x);
    }
    PUT(vec, d + n - 16, x);
  }
}

INLINE void fill64(byte* d, vec x) {
  PUT(vec, d, x);
  PUT(vec, d + 16, x);
  PUT(vec, d + 32, x);
  PUT(vec, d + 48, x);
}

#ifdef X86
/* Streaming stores only write full, aligned cache lines. Prefix and suffix stay cached. */
INLINE void stream_fill(byte* d, byte c, size_t n) {
  size_t lead = (-(uintptr_t)d) & 63u;
  __m128i x = _mm_set1_epi8((char)c);

  set_small(d, c, lead);
  d += lead;
  n -= lead;
  while (n >= 64) {
    for (unsigned j = 0; j < 64; j += 16)
      _mm_stream_si128((__m128i*)(d + j), x);
    d += 64;
    n -= 64;
  }
  _mm_sfence();
  set_small(d, c, n);
}
#endif

/* More than 128 bytes. */
INLINE void set_base(byte* d, byte c, size_t n) {
  vec x = splat(c);
  byte* last = d + n - 64;

#ifdef X86
  if (n >= NT_LIMIT) {
    stream_fill(d, c, n);
    return;
  }
#endif
  fill64(d, x);
  d += 64 - ((uintptr_t)d & 63u);
  while (d < last) {
    fill64(d, x);
    d += 64;
  }
  fill64(last, x);
}

#ifdef __x86_64__
AVX_INLINE void fill128(byte* d, wide x) {
  PUT(wide, d, x);
  PUT(wide, d + 32, x);
  PUT(wide, d + 64, x);
  PUT(wide, d + 96, x);
}

/* More than 128 bytes. Returns DST. */
static __attribute__((unused)) AVX2 void* set_avx2(void* dst, int c, size_t n) {
  byte* d = dst;
  __m256i x = _mm256_set1_epi8((char)c);

  if (n <= 256) {
    fill128(d, (wide)x);
    fill128(d + n - 128, (wide)x);
  } else if (n >= NT_LIMIT) {
    size_t lead = (-(uintptr_t)d) & 63u;

    set_small(d, c, lead);
    d += lead;
    n -= lead;
    while (n >= 64) {
      _mm256_stream_si256((__m256i*)d, x);
      _mm256_stream_si256((__m256i*)(d + 32), x);
      d += 64;
      n -= 64;
    }
    _mm_sfence();
    set_small(d, c, n);
  } else {
    byte* last = d + n - 128;

    PUT(wide, d, (wide)x);
    for (d += 32 - ((uintptr_t)d & 31u); d < last; d += 128)
      fill128(d, (wide)x);
    fill128(last, (wide)x);
  }
  _mm256_zeroupper();
  return dst;
}

/* More than 128 bytes. Returns DST. */
static __attribute__((noinline, unused)) void* set_large(void* dst, int c, size_t n) {
  if (mrun_has_avx2())
    return set_avx2(dst, c, n);
  set_base(dst, (byte)c, n);
  return dst;
}
#else
#define set_large set_base
#endif
#endif /* SIMD */

INLINE void fill_bytes(byte* d, byte c, size_t n) {
#ifdef SIMD
  if (n <= 64) {
    set_small(d, c, n);
  } else if (n <= 128) {
    vec x = splat(c);

    fill64(d, x);
    fill64(d + n - 64, x);
  } else {
#ifdef __x86_64__
    if (avx2_ready())
      set_avx2(d, c, n);
    else
#endif
      set_large(d, c, n);
  }
#else
  while (n && !WORD_ALIGNED(d)) {
    *d++ = c;
    --n;
  }
  for (; n >= sizeof(word); n -= sizeof(word), d += sizeof(word))
    *(word*)d = WORD_ONES * c;
  while (n) {
    *d++ = c;
    --n;
  }
#endif
}

#endif
