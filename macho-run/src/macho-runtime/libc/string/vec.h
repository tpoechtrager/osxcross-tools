/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The vector types of the string and memory functions of this directory: SSE on x86, NEON on ARM. ARMv6 has neither,
   and the functions are plain C there. AVX2 is only used on x86_64, in functions of their own that run after
   mrun_has_avx2(). Unaligned accesses are fine on all targets with SIMD. */
#ifndef MRUN_STRING_VEC_H
#define MRUN_STRING_VEC_H

#include <stddef.h>
#include <stdint.h>

#define INLINE static inline __attribute__((always_inline, unused))
typedef unsigned char byte;
/* A jump to a function with the same parameters, so that the caller needs no stack frame. Without it Clang calls the
   function when it sees that the result is a parameter of the caller. */
#define TAIL_CALL __attribute__((musttail)) return
/* From here on a copy or a fill writes past the caches (x86). */
#define NT_LIMIT ((size_t)64 * 1024 * 1024)

#if defined(__i386__) || defined(__x86_64__)
#if !defined(__SSE2__) || defined(__AVX__)
#error "Compile the baseline with SSE and without AVX."
#endif
#include <immintrin.h>
#define X86 1
#define SIMD 1
#elif defined(__aarch64__) || defined(__ARM_NEON)
#include <arm_neon.h>
#define SIMD 1
#elif defined(__arm__) && __ARM_ARCH >= 7
#error "Enable NEON for ARMv7."
#endif

#ifdef __x86_64__
#define AVX2 __attribute__((target("avx2"), noinline))
#define AVX_INLINE static inline __attribute__((target("avx2"), always_inline, unused))
typedef byte wide __attribute__((vector_size(32), aligned(1), may_alias));
/* cpu-x86_64.c */
int mrun_has_avx2(void);
extern unsigned mrun_avx2_state __attribute__((visibility("hidden")));
#endif

#ifdef SIMD
typedef uint16_t u16 __attribute__((aligned(1), may_alias));
typedef uint32_t u32 __attribute__((aligned(1), may_alias));
typedef uint64_t u64 __attribute__((aligned(1), may_alias));
typedef byte vec __attribute__((vector_size(16), aligned(1), may_alias));
#define GET(T, p) (*(const T*)(p))
#define PUT(T, p, x) (*(T*)(p) = (x))

/* Always snapshot both ends before the first store, including shifts by 1. */
#define MOVE_ENDS(T)                \
  do {                              \
    T a = GET(T, s);                \
    T b = GET(T, s + n - sizeof(T)); \
    PUT(T, d, a);                   \
    PUT(T, d + n - sizeof(T), b);   \
  } while (0)

/* Up to 64 bytes; the areas may overlap. */
INLINE void move_small(byte* d, const byte* s, size_t n) {
  if (n <= 16) {
    if (n >= 8) {
      MOVE_ENDS(u64);
    } else if (n >= 4) {
      MOVE_ENDS(u32);
    } else if (n >= 2) {
      u16 a = GET(u16, s);
      byte b = s[n - 1];

      PUT(u16, d, a);
      d[n - 1] = b;
    } else if (n) {
      *d = *s;
    }
  } else if (n <= 32) {
    MOVE_ENDS(vec);
  } else {
    vec a = GET(vec, s), b = GET(vec, s + 16);
    vec c = GET(vec, s + n - 32), e = GET(vec, s + n - 16);

    PUT(vec, d, a);
    PUT(vec, d + 16, b);
    PUT(vec, d + n - 32, c);
    PUT(vec, d + n - 16, e);
  }
}

/* A mask of lanes has one bit per byte with SSE and one nibble per byte with NEON. */
#ifdef X86
typedef unsigned lanes;

INLINE lanes lane_mask(vec flags) {
  return (unsigned)_mm_movemask_epi8((__m128i)flags);
}

INLINE unsigned first_lane(lanes m) {
  return (unsigned)__builtin_ctz(m);
}

INLINE unsigned last_lane(lanes m) {
  return 31u - (unsigned)__builtin_clz(m);
}

INLINE lanes before_lane(unsigned k) {
  return (1u << k) - 1;
}

INLINE lanes drop_lane(lanes m, unsigned k) {
  (void)k;
  return m & (m - 1);
}
#else
typedef uint64_t lanes;

INLINE lanes lane_mask(vec flags) {
  uint8x8_t packed = vshrn_n_u16(vreinterpretq_u16_u8((uint8x16_t)flags), 4);

  return vget_lane_u64(vreinterpret_u64_u8(packed), 0);
}

INLINE unsigned first_lane(lanes m) {
  return (unsigned)__builtin_ctzll(m) / 4;
}

INLINE unsigned last_lane(lanes m) {
  return 15u - (unsigned)__builtin_clzll(m) / 4;
}

INLINE lanes before_lane(unsigned k) {
  return ((lanes)1 << (4 * k)) - 1;
}

/* M without lane K, its first. */
INLINE lanes drop_lane(lanes m, unsigned k) {
  return m & ~((lanes)15 << (4 * k));
}
#endif

INLINE vec splat(byte c) {
  return (vec){0} + c;
}

INLINE lanes matches(vec v, byte c) {
  return lane_mask((vec)(v == splat(c)));
}

/* The smaller byte of each lane: zero where either is zero. */
INLINE vec min16(vec a, vec b) {
#ifdef X86
  return (vec)_mm_min_epu8((__m128i)a, (__m128i)b);
#else
  return (vec)vminq_u8((uint8x16_t)a, (uint8x16_t)b);
#endif
}

/* The index of the first zero byte of V, or 16. */
INLINE unsigned zero_index(vec v) {
  lanes z = matches(v, 0);

  return z ? first_lane(z) : 16;
}

/* The index of the first zero byte in four vectors that have one. */
INLINE unsigned first_zero64(vec x, vec y, vec z, vec w) {
#ifdef X86
  uint64_t low = matches(x, 0) | (uint64_t)matches(y, 0) << 16;
  uint64_t high = matches(z, 0) | (uint64_t)matches(w, 0) << 16;

  return (unsigned)__builtin_ctzll(low | high << 32);
#elif defined(__aarch64__)
  uint8x16_t bit = vreinterpretq_u8_u64(vdupq_n_u64(0x8040201008040201));
  uint8x16_t low = vpaddq_u8(vandq_u8((uint8x16_t)(x == 0), bit), vandq_u8((uint8x16_t)(y == 0), bit));
  uint8x16_t high = vpaddq_u8(vandq_u8((uint8x16_t)(z == 0), bit), vandq_u8((uint8x16_t)(w == 0), bit));
  uint8x16_t all = vpaddq_u8(low, high);

  return (unsigned)__builtin_ctzll(vgetq_lane_u64(vreinterpretq_u64_u8(vpaddq_u8(all, all)), 0));
#else
  unsigned k = zero_index(x);

  if (k == 16)
    k = 16 + zero_index(y);
  if (k == 32)
    k = 32 + zero_index(z);
  return k == 48 ? 48 + zero_index(w) : k;
#endif
}

/* The bytes from P to the end of its page. The vector code reads past the end of a string only inside the page of
   bytes that it may read. Pages are 4096 bytes or a multiple of that. */
INLINE size_t page_left(const void* p) {
  return 4096u - ((uintptr_t)p & 4095u);
}

#ifdef __x86_64__
/* mrun_has_avx2() without a call, so that the function that asks needs no stack frame. It is also 0 before the first
   mrun_has_avx2(): then the function for the other case asks that. */
INLINE int avx2_ready(void) {
  return __atomic_load_n(&mrun_avx2_state, __ATOMIC_RELAXED) >= 2;
}

AVX_INLINE unsigned mask32(wide flags) {
  return (unsigned)_mm256_movemask_epi8((__m256i)flags);
}

AVX_INLINE wide broadcast32(byte c) {
  return (wide)_mm256_set1_epi8((char)c);
}

AVX_INLINE wide min32(wide a, wide b) {
  return (wide)_mm256_min_epu8((__m256i)a, (__m256i)b);
}

AVX_INLINE unsigned zero32(wide x) {
  return mask32((wide)(x == (wide){0}));
}

/* The index of the first zero byte in four vectors that have one. */
AVX_INLINE unsigned first_zero128(wide x, wide y, wide z, wide w) {
  uint64_t low = zero32(x) | (uint64_t)zero32(y) << 32;
  uint64_t high = zero32(z) | (uint64_t)zero32(w) << 32;

  return low ? (unsigned)__builtin_ctzll(low) : 64 + (unsigned)__builtin_ctzll(high);
}
#endif
#endif /* SIMD */

#endif
