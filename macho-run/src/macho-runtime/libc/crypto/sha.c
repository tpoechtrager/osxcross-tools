/* The compression functions of SHA-1 and SHA-256: plain C, and on x86 the SHA extensions where the CPU has them. The
   functions compute on the caller's data only, so this file is not compiled with mrunlibc.h (the scheduler may preempt
   a thread in it).

   Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT
   The code for the SHA extensions follows common/crypto/builtin/sha.cpp. */
#include <stdint.h>

#include "sha.h"

#define ROTL(x, n) (((x) << (n)) | ((x) >> (32 - (n))))
#define ROTR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static uint32_t load_be32(const unsigned char* p) {
  return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static const uint32_t sha256_k[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98,
    0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786,
    0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8,
    0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
    0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819,
    0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a,
    0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7,
    0xc67178f2};

static void sha256_plain(void* st, size_t nblocks, const void* data) {
  uint32_t* h = st;
  const unsigned char* p = data;

  while (nblocks--) {
    uint32_t w[64], a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];

    for (int i = 0; i < 16; i++)
      w[i] = load_be32(p + 4 * i);

    for (int i = 16; i < 64; i++) {
      uint32_t s0 = ROTR(w[i - 15], 7) ^ ROTR(w[i - 15], 18) ^ (w[i - 15] >> 3);
      uint32_t s1 = ROTR(w[i - 2], 17) ^ ROTR(w[i - 2], 19) ^ (w[i - 2] >> 10);

      w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }

    for (int i = 0; i < 64; i++) {
      uint32_t t1 = hh + (ROTR(e, 6) ^ ROTR(e, 11) ^ ROTR(e, 25)) + ((e & f) ^ (~e & g)) + sha256_k[i] + w[i];
      uint32_t t2 = (ROTR(a, 2) ^ ROTR(a, 13) ^ ROTR(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));

      hh = g;
      g = f;
      f = e;
      e = d + t1;
      d = c;
      c = b;
      b = a;
      a = t1 + t2;
    }

    h[0] += a;
    h[1] += b;
    h[2] += c;
    h[3] += d;
    h[4] += e;
    h[5] += f;
    h[6] += g;
    h[7] += hh;
    p += 64;
  }
}

static void sha1_plain(void* st, size_t nblocks, const void* data) {
  uint32_t* h = st;
  const unsigned char* p = data;

  while (nblocks--) {
    uint32_t w[80], a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];

    for (int i = 0; i < 16; i++)
      w[i] = load_be32(p + 4 * i);

    for (int i = 16; i < 80; i++)
      w[i] = ROTL(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);

    for (int i = 0; i < 80; i++) {
      uint32_t f, k;

      if (i < 20) {
        f = (b & c) | (~b & d);
        k = 0x5a827999;
      } else if (i < 40) {
        f = b ^ c ^ d;
        k = 0x6ed9eba1;
      } else if (i < 60) {
        f = (b & c) | (b & d) | (c & d);
        k = 0x8f1bbcdc;
      } else {
        f = b ^ c ^ d;
        k = 0xca62c1d6;
      }

      uint32_t t = ROTL(a, 5) + f + e + k + w[i];

      e = d;
      d = c;
      c = ROTL(b, 30);
      b = a;
      a = t;
    }

    h[0] += a;
    h[1] += b;
    h[2] += c;
    h[3] += d;
    h[4] += e;
    p += 64;
  }
}

#if defined(__x86_64__) || defined(__i386__)
/* ---- the SHA extensions of x86 ---- */
#include <cpuid.h>
#include <immintrin.h>

#define SHA_NI __attribute__((target("sha,ssse3,sse4.1"), noinline))

/* 0 not asked yet, 1 the plain code, 2 the SHA extensions. A test may set it. It needs no initializer and no lock:
   threads that ask at the same time store the same value. */
unsigned mrun_sha_state;

static __attribute__((cold, noinline)) int probe_sha(void) {
  unsigned a, b, c, d;

  __cpuid_count(0, 0, a, b, c, d);
  if (a < 7)
    return 0;
  __cpuid_count(1, 0, a, b, c, d);
  if (!(c & (1u << 9)) || !(c & (1u << 19))) /* SSSE3, SSE4.1 */
    return 0;
  __cpuid_count(7, 0, a, b, c, d);
  return (b >> 29) & 1u;
}

static int has_sha(void) {
  unsigned v = __atomic_load_n(&mrun_sha_state, __ATOMIC_RELAXED);

  if (!v) {
    v = 1u + (unsigned)probe_sha();
    __atomic_store_n(&mrun_sha_state, v, __ATOMIC_RELAXED);
  }
  return v == 2;
}

/* Each group of 4 rounds adds the schedule words w[i % 4] and computes the next ones; the loops are unrolled so that
   the words stay in registers. */
static SHA_NI void sha256_ni(uint32_t* state, size_t nblocks, const unsigned char* block) {
  const __m128i swap = _mm_set_epi64x(0x0c0d0e0f08090a0bLL, 0x0405060700010203LL);
  /* The instructions want the state as ABEF and CDGH. */
  __m128i tmp = _mm_loadu_si128((const __m128i_u*)state);
  __m128i state1 = _mm_loadu_si128((const __m128i_u*)(state + 4));

  tmp = _mm_shuffle_epi32(tmp, 0xb1);
  state1 = _mm_shuffle_epi32(state1, 0x1b);

  __m128i state0 = _mm_alignr_epi8(tmp, state1, 8);

  state1 = _mm_blend_epi16(state1, tmp, 0xf0);

  for (; nblocks; --nblocks, block += 64) {
    const __m128i saved0 = state0, saved1 = state1;
    __m128i w[4];

#pragma clang loop unroll(full)
    for (int i = 0; i < 16; ++i) {
      if (i < 4) {
        w[i] = _mm_shuffle_epi8(_mm_loadu_si128((const __m128i_u*)(block + 16 * i)), swap);
      } else {
        /* W[i] from W[i-4] .. W[i-1], which are w[i & 3] .. w[(i + 3) & 3]. */
        __m128i t = _mm_sha256msg1_epu32(w[i & 3], w[(i + 1) & 3]);

        t = _mm_add_epi32(t, _mm_alignr_epi8(w[(i + 3) & 3], w[(i + 2) & 3], 4));
        w[i & 3] = _mm_sha256msg2_epu32(t, w[(i + 3) & 3]);
      }

      __m128i msg = _mm_add_epi32(w[i & 3], _mm_loadu_si128((const __m128i_u*)(sha256_k + 4 * i)));

      state1 = _mm_sha256rnds2_epu32(state1, state0, msg);
      msg = _mm_shuffle_epi32(msg, 0x0e);
      state0 = _mm_sha256rnds2_epu32(state0, state1, msg);
    }
    state0 = _mm_add_epi32(state0, saved0);
    state1 = _mm_add_epi32(state1, saved1);
  }

  tmp = _mm_shuffle_epi32(state0, 0x1b);
  state1 = _mm_shuffle_epi32(state1, 0xb1);
  state0 = _mm_blend_epi16(tmp, state1, 0xf0);
  state1 = _mm_alignr_epi8(state1, tmp, 8);
  _mm_storeu_si128((__m128i_u*)state, state0);
  _mm_storeu_si128((__m128i_u*)(state + 4), state1);
}

/* One group of 4 rounds of SHA-1 with the function number F (0 to 3, an immediate of the instruction). */
#define SHA1_GROUP(group, f)                                                          \
  do {                                                                                \
    const int i = (group);                                                            \
    if (i < 4) {                                                                      \
      w[i] = _mm_shuffle_epi8(_mm_loadu_si128((const __m128i_u*)(block + 16 * i)), swap); \
    } else {                                                                          \
      __m128i t = _mm_sha1msg1_epu32(w[i & 3], w[(i + 1) & 3]);                        \
      t = _mm_xor_si128(t, w[(i + 2) & 3]);                                           \
      w[i & 3] = _mm_sha1msg2_epu32(t, w[(i + 3) & 3]);                                \
    }                                                                                 \
    const __m128i e = i == 0 ? _mm_add_epi32(e0, w[0]) : _mm_sha1nexte_epu32(previous, w[i & 3]); \
    previous = abcd;                                                                  \
    abcd = _mm_sha1rnds4_epu32(abcd, e, f);                                           \
  } while (0)

static SHA_NI void sha1_ni(uint32_t* state, size_t nblocks, const unsigned char* block) {
  const __m128i swap = _mm_set_epi64x(0x0001020304050607LL, 0x08090a0b0c0d0e0fLL);
  __m128i abcd = _mm_shuffle_epi32(_mm_loadu_si128((const __m128i_u*)state), 0x1b);
  __m128i e0 = _mm_set_epi32((int)state[4], 0, 0, 0);
  __m128i previous = abcd;

  for (; nblocks; --nblocks, block += 64) {
    const __m128i saved = abcd;
    __m128i w[4];

    SHA1_GROUP(0, 0);
    SHA1_GROUP(1, 0);
    SHA1_GROUP(2, 0);
    SHA1_GROUP(3, 0);
    SHA1_GROUP(4, 0);
    SHA1_GROUP(5, 1);
    SHA1_GROUP(6, 1);
    SHA1_GROUP(7, 1);
    SHA1_GROUP(8, 1);
    SHA1_GROUP(9, 1);
    SHA1_GROUP(10, 2);
    SHA1_GROUP(11, 2);
    SHA1_GROUP(12, 2);
    SHA1_GROUP(13, 2);
    SHA1_GROUP(14, 2);
    SHA1_GROUP(15, 3);
    SHA1_GROUP(16, 3);
    SHA1_GROUP(17, 3);
    SHA1_GROUP(18, 3);
    SHA1_GROUP(19, 3);

    e0 = _mm_sha1nexte_epu32(previous, e0);
    abcd = _mm_add_epi32(abcd, saved);
    previous = abcd;
  }

  _mm_storeu_si128((__m128i_u*)state, _mm_shuffle_epi32(abcd, 0x1b));
  state[4] = (uint32_t)_mm_extract_epi32(e0, 3);
}
#endif

void mrun_sha1_compress(void* state, size_t nblocks, const void* data) {
#if defined(__x86_64__) || defined(__i386__)
  if (has_sha()) {
    sha1_ni(state, nblocks, data);
    return;
  }
#endif
  sha1_plain(state, nblocks, data);
}

void mrun_sha256_compress(void* state, size_t nblocks, const void* data) {
#if defined(__x86_64__) || defined(__i386__)
  if (has_sha()) {
    sha256_ni(state, nblocks, data);
    return;
  }
#endif
  sha256_plain(state, nblocks, data);
}
