/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: MIT                                       *
 *                                                                     *
 *  Permission is hereby granted, free of charge, to any person        *
 *  obtaining a copy of this software and associated documentation     *
 *  files (the "Software"), to deal in the Software without            *
 *  restriction, including without limitation the rights to use, copy, *
 *  modify, merge, publish, distribute, sublicense, and/or sell copies *
 *  of the Software, and to permit persons to whom the Software is     *
 *  furnished to do so, subject to the following conditions:           *
 *                                                                     *
 *  The above copyright notice and this permission notice shall be     *
 *  included in all copies or substantial portions of the Software.    *
 *                                                                     *
 *  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,    *
 *  EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES    *
 *  OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND           *
 *  NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT        *
 *  HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,       *
 *  WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING       *
 *  FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR      *
 *  OTHER DEALINGS IN THE SOFTWARE.                                    *
 ***********************************************************************/

#include "common/crypto/builtin/sha.h"

#include <cstdlib>
#include <cstring>

namespace crypto {
namespace builtin {

namespace {

inline uint32_t rotl32(uint32_t x, unsigned n) {
  return (x << n) | (x >> (32 - n));
}

inline uint32_t rotr32(uint32_t x, unsigned n) {
  return (x >> n) | (x << (32 - n));
}

inline uint64_t rotr64(uint64_t x, unsigned n) {
  return (x >> n) | (x << (64 - n));
}

inline uint32_t loadBE32(const uint8_t *p) {
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) |
         (uint32_t(p[2]) << 8) | uint32_t(p[3]);
}

inline uint64_t loadBE64(const uint8_t *p) {
  return (uint64_t(loadBE32(p)) << 32) | loadBE32(p + 4);
}

inline void storeBE32(uint8_t *p, uint32_t x) {
  p[0] = uint8_t(x >> 24);
  p[1] = uint8_t(x >> 16);
  p[2] = uint8_t(x >> 8);
  p[3] = uint8_t(x);
}

inline void storeBE64(uint8_t *p, uint64_t x) {
  storeBE32(p, uint32_t(x >> 32));
  storeBE32(p + 4, uint32_t(x));
}

// Feeds data through a block buffer. Shared by all hashes, which differ
// only in the block size and the compression function.
template <typename Hash, size_t blockSize>
void bufferedUpdate(Hash &hash, uint8_t (&buffer)[blockSize],
                    size_t &bufferSize, const uint8_t *data, size_t size,
                    void (Hash::*compress)(const uint8_t *, size_t)) {
  if (bufferSize) {
    size_t n = blockSize - bufferSize;

    if (n > size)
      n = size;

    std::memcpy(buffer + bufferSize, data, n);
    bufferSize += n;
    data += n;
    size -= n;

    if (bufferSize < blockSize)
      return;

    (hash.*compress)(buffer, 1);
    bufferSize = 0;
  }

  const size_t blocks = size / blockSize;

  if (blocks) {
    (hash.*compress)(data, blocks);
    data += blocks * blockSize;
    size -= blocks * blockSize;
  }

  if (size) {
    std::memcpy(buffer, data, size);
    bufferSize = size;
  }
}

// The constants of FIPS 180-4, 4.2.2: the first 32 bits of the fractional
// parts of the cube roots of the first 64 primes.
const uint32_t Sha256K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5,
    0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
    0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
    0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7,
    0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
    0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
    0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5,
    0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
    0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

// FIPS 180-4, 4.2.3: the first 64 bits of the fractional parts of the cube
// roots of the first 80 primes.
const uint64_t Sha512K[80] = {
    0x428a2f98d728ae22ULL, 0x7137449123ef65cdULL,
    0xb5c0fbcfec4d3b2fULL, 0xe9b5dba58189dbbcULL,
    0x3956c25bf348b538ULL, 0x59f111f1b605d019ULL,
    0x923f82a4af194f9bULL, 0xab1c5ed5da6d8118ULL,
    0xd807aa98a3030242ULL, 0x12835b0145706fbeULL,
    0x243185be4ee4b28cULL, 0x550c7dc3d5ffb4e2ULL,
    0x72be5d74f27b896fULL, 0x80deb1fe3b1696b1ULL,
    0x9bdc06a725c71235ULL, 0xc19bf174cf692694ULL,
    0xe49b69c19ef14ad2ULL, 0xefbe4786384f25e3ULL,
    0x0fc19dc68b8cd5b5ULL, 0x240ca1cc77ac9c65ULL,
    0x2de92c6f592b0275ULL, 0x4a7484aa6ea6e483ULL,
    0x5cb0a9dcbd41fbd4ULL, 0x76f988da831153b5ULL,
    0x983e5152ee66dfabULL, 0xa831c66d2db43210ULL,
    0xb00327c898fb213fULL, 0xbf597fc7beef0ee4ULL,
    0xc6e00bf33da88fc2ULL, 0xd5a79147930aa725ULL,
    0x06ca6351e003826fULL, 0x142929670a0e6e70ULL,
    0x27b70a8546d22ffcULL, 0x2e1b21385c26c926ULL,
    0x4d2c6dfc5ac42aedULL, 0x53380d139d95b3dfULL,
    0x650a73548baf63deULL, 0x766a0abb3c77b2a8ULL,
    0x81c2c92e47edaee6ULL, 0x92722c851482353bULL,
    0xa2bfe8a14cf10364ULL, 0xa81a664bbc423001ULL,
    0xc24b8b70d0f89791ULL, 0xc76c51a30654be30ULL,
    0xd192e819d6ef5218ULL, 0xd69906245565a910ULL,
    0xf40e35855771202aULL, 0x106aa07032bbd1b8ULL,
    0x19a4c116b8d2d0c8ULL, 0x1e376c085141ab53ULL,
    0x2748774cdf8eeb99ULL, 0x34b0bcb5e19b48a8ULL,
    0x391c0cb3c5c95a63ULL, 0x4ed8aa4ae3418acbULL,
    0x5b9cca4f7763e373ULL, 0x682e6ff3d6b2b8a3ULL,
    0x748f82ee5defb2fcULL, 0x78a5636f43172f60ULL,
    0x84c87814a1f0ab72ULL, 0x8cc702081a6439ecULL,
    0x90befffa23631e28ULL, 0xa4506cebde82bde9ULL,
    0xbef9a3f7b2c67915ULL, 0xc67178f2e372532bULL,
    0xca273eceea26619cULL, 0xd186b8c721c0c207ULL,
    0xeada7dd6cde0eb1eULL, 0xf57d4f7fee6ed178ULL,
    0x06f067aa72176fbaULL, 0x0a637dc5a2c898a6ULL,
    0x113f9804bef90daeULL, 0x1b710b35131c471bULL,
    0x28db77f523047d84ULL, 0x32caab7b40c72493ULL,
    0x3c9ebe0a15c9bebcULL, 0x431d67c49c100d4cULL,
    0x4cc5d4becb3e42b6ULL, 0x597f299cfc657e2aULL,
    0x5fcb6fab3ad6faecULL, 0x6c44198c4a475817ULL,
};

// FIPS 180-4, 5.3.3: the first 32 bits of the fractional parts of the square
// roots of the first eight primes.
const uint32_t Sha256Initial[8] = {
    0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
    0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19,
};

// FIPS 180-4, 5.3.5: the same of the first eight primes.
const uint64_t Sha512Initial[8] = {
    0x6a09e667f3bcc908ULL, 0xbb67ae8584caa73bULL,
    0x3c6ef372fe94f82bULL, 0xa54ff53a5f1d36f1ULL,
    0x510e527fade682d1ULL, 0x9b05688c2b3e6c1fULL,
    0x1f83d9abfb41bd6bULL, 0x5be0cd19137e2179ULL,
};

// FIPS 180-4, 5.3.4: the first 64 bits of the fractional parts of the square
// roots of the ninth through sixteenth primes.
const uint64_t Sha384Initial[8] = {
    0xcbbb9d5dc1059ed8ULL, 0x629a292a367cd507ULL,
    0x9159015a3070dd17ULL, 0x152fecd8f70e5939ULL,
    0x67332667ffc00b31ULL, 0x8eb44a8768581511ULL,
    0xdb0c2e0d64f98fa7ULL, 0x47b5481dbefa4fa4ULL,
};

// Appends the padding of FIPS 180-4, 5.1: a 1 bit, zeros, and the message
// length in bits in the last lengthSize bytes of the final block.
template <typename Hash, size_t blockSize>
void pad(Hash &hash, uint8_t (&buffer)[blockSize], size_t &bufferSize,
         uint64_t totalSize, size_t lengthSize,
         void (Hash::*compress)(const uint8_t *, size_t)) {
  buffer[bufferSize++] = 0x80;

  if (bufferSize > blockSize - lengthSize) {
    std::memset(buffer + bufferSize, 0, blockSize - bufferSize);
    (hash.*compress)(buffer, 1);
    bufferSize = 0;
  }

  std::memset(buffer + bufferSize, 0, blockSize - 8 - bufferSize);
  storeBE64(buffer + blockSize - 8, totalSize << 3);
  (hash.*compress)(buffer, 1);
  bufferSize = 0;
}

} // unnamed namespace

constexpr size_t Sha1::DigestSize;
constexpr size_t Sha1::BlockSize;
constexpr size_t Sha256::DigestSize;
constexpr size_t Sha256::BlockSize;
constexpr size_t Sha384::DigestSize;
constexpr size_t Sha512::DigestSize;
constexpr size_t Sha512::BlockSize;

//
// The compression functions of SHA-1 and SHA-256. On x86 CPUs with the SHA
// extensions (CPUID leaf 7: SHA; leaf 1: SSSE3 and SSE4.1) they use SHA-NI;
// the choice is made once, at the first use. OSXCROSS_TOOLS_SHA=generic
// selects the C code. Only the functions with SHA-NI instructions are
// compiled for the CPU features; the rest of the file is not.
//

#if (defined(__x86_64__) || defined(__i386__)) &&                          \
    ((defined(__clang__) && __clang_major__ >= 4) ||                       \
     (!defined(__clang__) && defined(__GNUC__) && __GNUC__ >= 5))
#define OSXCROSS_SHA_NI 1
#include <cpuid.h>
#include <immintrin.h>
#endif

namespace {

void sha1CompressGeneric(uint32_t *state, const uint8_t *blocks,
                         size_t count);
void sha256CompressGeneric(uint32_t *state, const uint8_t *blocks,
                           size_t count);

#ifdef OSXCROSS_SHA_NI

#define OSXCROSS_SHA_NI_TARGET __attribute__((target("sha,ssse3,sse4.1")))

// Each group of 4 rounds adds the schedule words w[i % 4] and then
// computes the next ones; the loops are unrolled so that the words stay
// in registers.
#if defined(__clang__)
#define OSXCROSS_SHA_UNROLL _Pragma("clang loop unroll(full)")
#elif defined(__GNUC__) && __GNUC__ >= 8
#define OSXCROSS_SHA_UNROLL _Pragma("GCC unroll 16")
#else
#define OSXCROSS_SHA_UNROLL
#endif

OSXCROSS_SHA_NI_TARGET
void sha256CompressNI(uint32_t *state, const uint8_t *block, size_t count) {
  const __m128i byteSwap =
      _mm_set_epi64x(0x0c0d0e0f08090a0bLL, 0x0405060700010203LL);
  // The instructions want the state as ABEF and CDGH.
  __m128i tmp = _mm_loadu_si128(reinterpret_cast<const __m128i *>(state));
  __m128i state1 =
      _mm_loadu_si128(reinterpret_cast<const __m128i *>(state + 4));
  tmp = _mm_shuffle_epi32(tmp, 0xb1);
  state1 = _mm_shuffle_epi32(state1, 0x1b);
  __m128i state0 = _mm_alignr_epi8(tmp, state1, 8);
  state1 = _mm_blend_epi16(state1, tmp, 0xf0);
  __m128i w[4];

  for (; count; --count, block += 64) {
    const __m128i saved0 = state0;
    const __m128i saved1 = state1;

    OSXCROSS_SHA_UNROLL
    for (int i = 0; i < 16; ++i) {
      if (i < 4) {
        w[i] = _mm_shuffle_epi8(
            _mm_loadu_si128(
                reinterpret_cast<const __m128i *>(block + 16 * i)),
            byteSwap);
      } else {
        // W[i] from W[i-4] .. W[i-1], which are w[i & 3] .. w[(i + 3) & 3].
        __m128i t = _mm_sha256msg1_epu32(w[i & 3], w[(i + 1) & 3]);
        t = _mm_add_epi32(
            t, _mm_alignr_epi8(w[(i + 3) & 3], w[(i + 2) & 3], 4));
        w[i & 3] = _mm_sha256msg2_epu32(t, w[(i + 3) & 3]);
      }

      __m128i msg = _mm_add_epi32(
          w[i & 3], _mm_loadu_si128(
                        reinterpret_cast<const __m128i *>(Sha256K + 4 * i)));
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
  _mm_storeu_si128(reinterpret_cast<__m128i *>(state), state0);
  _mm_storeu_si128(reinterpret_cast<__m128i *>(state + 4), state1);
}

// One group of 4 rounds of SHA-1 with the function number 'f' (0 to 3,
// the immediate of the instruction): 'group' is the number of the group.
#define OSXCROSS_SHA1_GROUP(group, f)                                         \
  do {                                                                        \
    const int i = (group);                                                    \
    if (i < 4) {                                                              \
      w[i] = _mm_shuffle_epi8(                                                \
          _mm_loadu_si128(                                                    \
              reinterpret_cast<const __m128i *>(block + 16 * i)),             \
          byteSwap);                                                          \
    } else {                                                                  \
      __m128i t = _mm_sha1msg1_epu32(w[i & 3], w[(i + 1) & 3]);               \
      t = _mm_xor_si128(t, w[(i + 2) & 3]);                                   \
      w[i & 3] = _mm_sha1msg2_epu32(t, w[(i + 3) & 3]);                       \
    }                                                                         \
    const __m128i e = i == 0 ? _mm_add_epi32(e0, w[0])                        \
                             : _mm_sha1nexte_epu32(previous, w[i & 3]);       \
    previous = abcd;                                                          \
    abcd = _mm_sha1rnds4_epu32(abcd, e, f);                                   \
  } while (0)

OSXCROSS_SHA_NI_TARGET
void sha1CompressNI(uint32_t *state, const uint8_t *block, size_t count) {
  const __m128i byteSwap =
      _mm_set_epi64x(0x0001020304050607LL, 0x08090a0b0c0d0e0fLL);
  __m128i abcd = _mm_shuffle_epi32(
      _mm_loadu_si128(reinterpret_cast<const __m128i *>(state)), 0x1b);
  __m128i e0 = _mm_set_epi32(static_cast<int>(state[4]), 0, 0, 0);
  __m128i previous = abcd;
  __m128i w[4];

  for (; count; --count, block += 64) {
    const __m128i savedAbcd = abcd;

    OSXCROSS_SHA1_GROUP(0, 0);
    OSXCROSS_SHA1_GROUP(1, 0);
    OSXCROSS_SHA1_GROUP(2, 0);
    OSXCROSS_SHA1_GROUP(3, 0);
    OSXCROSS_SHA1_GROUP(4, 0);
    OSXCROSS_SHA1_GROUP(5, 1);
    OSXCROSS_SHA1_GROUP(6, 1);
    OSXCROSS_SHA1_GROUP(7, 1);
    OSXCROSS_SHA1_GROUP(8, 1);
    OSXCROSS_SHA1_GROUP(9, 1);
    OSXCROSS_SHA1_GROUP(10, 2);
    OSXCROSS_SHA1_GROUP(11, 2);
    OSXCROSS_SHA1_GROUP(12, 2);
    OSXCROSS_SHA1_GROUP(13, 2);
    OSXCROSS_SHA1_GROUP(14, 2);
    OSXCROSS_SHA1_GROUP(15, 3);
    OSXCROSS_SHA1_GROUP(16, 3);
    OSXCROSS_SHA1_GROUP(17, 3);
    OSXCROSS_SHA1_GROUP(18, 3);
    OSXCROSS_SHA1_GROUP(19, 3);

    e0 = _mm_sha1nexte_epu32(previous, e0);
    abcd = _mm_add_epi32(abcd, savedAbcd);
    previous = abcd;
  }

  _mm_storeu_si128(reinterpret_cast<__m128i *>(state),
                   _mm_shuffle_epi32(abcd, 0x1b));
  state[4] = static_cast<uint32_t>(_mm_extract_epi32(e0, 3));
}

bool hasShaNI() {
  unsigned eax, ebx, ecx, edx;

  if (!__get_cpuid(1, &eax, &ebx, &ecx, &edx))
    return false;

  const bool ssse3 = (ecx & (1u << 9)) != 0;
  const bool sse41 = (ecx & (1u << 19)) != 0;

  if (!ssse3 || !sse41 || __get_cpuid_max(0, nullptr) < 7)
    return false;

  __cpuid_count(7, 0, eax, ebx, ecx, edx);
  return (ebx & (1u << 29)) != 0;
}

#endif // OSXCROSS_SHA_NI

typedef void (*CompressFunction)(uint32_t *state, const uint8_t *blocks,
                                size_t count);

struct ShaDispatch {
  CompressFunction sha1;
  CompressFunction sha256;
  const char *name;
};

ShaDispatch chooseSha() {
  ShaDispatch dispatch = {sha1CompressGeneric, sha256CompressGeneric,
                          "generic"};
#ifdef OSXCROSS_SHA_NI
  const char *forced = std::getenv("OSXCROSS_TOOLS_SHA");

  if (!(forced && std::strcmp(forced, "generic") == 0) && hasShaNI()) {
    dispatch.sha1 = sha1CompressNI;
    dispatch.sha256 = sha256CompressNI;
    dispatch.name = "sha-ni";
  }
#endif
  return dispatch;
}

const ShaDispatch &getBestSha() {
  static const ShaDispatch Best = chooseSha();
  return Best;
}

ShaDispatch &getSha() {
  static ShaDispatch current = getBestSha();
  return current;
}

} // unnamed namespace

const char *getShaImplementation() { return getSha().name; }

void useGenericSha(bool generic) {
  if (generic) {
    ShaDispatch &current = getSha();
    current.sha1 = sha1CompressGeneric;
    current.sha256 = sha256CompressGeneric;
    current.name = "generic";
  } else {
    getSha() = getBestSha();
  }
}

//
// SHA-1 (FIPS 180-4, 6.1)
//

void Sha1::reset() {
  state[0] = 0x67452301;
  state[1] = 0xefcdab89;
  state[2] = 0x98badcfe;
  state[3] = 0x10325476;
  state[4] = 0xc3d2e1f0;
  bufferSize = 0;
  totalSize = 0;
}

void Sha1::update(const uint8_t *data, size_t size) {
  totalSize += size;
  bufferedUpdate(*this, buffer, bufferSize, data, size, &Sha1::compress);
}

void Sha1::compress(const uint8_t *blocks, size_t count) {
  getSha().sha1(state, blocks, count);
}

void Sha1::finish(uint8_t *digest) {
  pad(*this, buffer, bufferSize, totalSize, 8, &Sha1::compress);

  for (int i = 0; i < 5; ++i)
    storeBE32(digest + 4 * i, state[i]);
}

namespace {

void sha1Block(uint32_t *state, const uint8_t *block) {
  uint32_t w[80];

  for (int t = 0; t < 16; ++t)
    w[t] = loadBE32(block + 4 * t);

  for (int t = 16; t < 80; ++t)
    w[t] = rotl32(w[t - 3] ^ w[t - 8] ^ w[t - 14] ^ w[t - 16], 1);

  uint32_t a = state[0], b = state[1], c = state[2], d = state[3],
           e = state[4];

  for (int t = 0; t < 80; ++t) {
    uint32_t f, k;

    if (t < 20) {
      f = (b & c) | (~b & d);
      k = 0x5a827999;
    } else if (t < 40) {
      f = b ^ c ^ d;
      k = 0x6ed9eba1;
    } else if (t < 60) {
      f = (b & c) | (b & d) | (c & d);
      k = 0x8f1bbcdc;
    } else {
      f = b ^ c ^ d;
      k = 0xca62c1d6;
    }

    uint32_t temp = rotl32(a, 5) + f + e + k + w[t];
    e = d;
    d = c;
    c = rotl32(b, 30);
    b = a;
    a = temp;
  }

  state[0] += a;
  state[1] += b;
  state[2] += c;
  state[3] += d;
  state[4] += e;
}

void sha1CompressGeneric(uint32_t *state, const uint8_t *blocks,
                         size_t count) {
  for (; count; --count, blocks += Sha1::BlockSize)
    sha1Block(state, blocks);
}

} // unnamed namespace

//
// SHA-256 (FIPS 180-4, 6.2)
//

void Sha256::reset() {
  std::memcpy(state, Sha256Initial, sizeof(state));
  bufferSize = 0;
  totalSize = 0;
}

void Sha256::update(const uint8_t *data, size_t size) {
  totalSize += size;
  bufferedUpdate(*this, buffer, bufferSize, data, size, &Sha256::compress);
}

void Sha256::compress(const uint8_t *blocks, size_t count) {
  getSha().sha256(state, blocks, count);
}

void Sha256::finish(uint8_t *digest) {
  pad(*this, buffer, bufferSize, totalSize, 8, &Sha256::compress);

  for (int i = 0; i < 8; ++i)
    storeBE32(digest + 4 * i, state[i]);
}

namespace {

void sha256Block(uint32_t *state, const uint8_t *block) {
  uint32_t w[64];

  for (int t = 0; t < 16; ++t)
    w[t] = loadBE32(block + 4 * t);

  for (int t = 16; t < 64; ++t) {
    uint32_t s0 = rotr32(w[t - 15], 7) ^ rotr32(w[t - 15], 18) ^
                  (w[t - 15] >> 3);
    uint32_t s1 = rotr32(w[t - 2], 17) ^ rotr32(w[t - 2], 19) ^
                  (w[t - 2] >> 10);
    w[t] = s1 + w[t - 7] + s0 + w[t - 16];
  }

  uint32_t a = state[0], b = state[1], c = state[2], d = state[3],
           e = state[4], f = state[5], g = state[6], h = state[7];

  for (int t = 0; t < 64; ++t) {
    uint32_t sum1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
    uint32_t ch = (e & f) ^ (~e & g);
    uint32_t t1 = h + sum1 + ch + Sha256K[t] + w[t];
    uint32_t sum0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
    uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
    uint32_t t2 = sum0 + maj;
    h = g;
    g = f;
    f = e;
    e = d + t1;
    d = c;
    c = b;
    b = a;
    a = t1 + t2;
  }

  state[0] += a;
  state[1] += b;
  state[2] += c;
  state[3] += d;
  state[4] += e;
  state[5] += f;
  state[6] += g;
  state[7] += h;
}

void sha256CompressGeneric(uint32_t *state, const uint8_t *blocks,
                           size_t count) {
  for (; count; --count, blocks += Sha256::BlockSize)
    sha256Block(state, blocks);
}

} // unnamed namespace

//
// SHA-512 and SHA-384 (FIPS 180-4, 6.4 and 6.5)
//

Sha512::Sha512() : Sha512(Sha512Initial, DigestSize) {}

Sha512::Sha512(const uint64_t *initial, size_t digestSize)
    : initial(initial), digestSize(digestSize) {
  reset();
}

Sha384::Sha384() : Sha512(Sha384Initial, DigestSize) {}

void Sha512::reset() {
  std::memcpy(state, initial, sizeof(state));
  bufferSize = 0;
  totalSize = 0;
}

void Sha512::update(const uint8_t *data, size_t size) {
  totalSize += size;
  bufferedUpdate(*this, buffer, bufferSize, data, size, &Sha512::compress);
}

void Sha512::finish(uint8_t *digest) {
  // The length field has 16 bytes; its upper 8 stay zero.
  pad(*this, buffer, bufferSize, totalSize, 16, &Sha512::compress);

  for (size_t i = 0; i < digestSize / 8; ++i)
    storeBE64(digest + 8 * i, state[i]);
}

void Sha512::compress(const uint8_t *blocks, size_t count) {
  for (; count; --count, blocks += BlockSize)
    compressBlock(blocks);
}

void Sha512::compressBlock(const uint8_t *block) {
  uint64_t w[80];

  for (int t = 0; t < 16; ++t)
    w[t] = loadBE64(block + 8 * t);

  for (int t = 16; t < 80; ++t) {
    uint64_t s0 = rotr64(w[t - 15], 1) ^ rotr64(w[t - 15], 8) ^
                  (w[t - 15] >> 7);
    uint64_t s1 = rotr64(w[t - 2], 19) ^ rotr64(w[t - 2], 61) ^
                  (w[t - 2] >> 6);
    w[t] = s1 + w[t - 7] + s0 + w[t - 16];
  }

  uint64_t a = state[0], b = state[1], c = state[2], d = state[3],
           e = state[4], f = state[5], g = state[6], h = state[7];

  for (int t = 0; t < 80; ++t) {
    uint64_t sum1 = rotr64(e, 14) ^ rotr64(e, 18) ^ rotr64(e, 41);
    uint64_t ch = (e & f) ^ (~e & g);
    uint64_t t1 = h + sum1 + ch + Sha512K[t] + w[t];
    uint64_t sum0 = rotr64(a, 28) ^ rotr64(a, 34) ^ rotr64(a, 39);
    uint64_t maj = (a & b) ^ (a & c) ^ (b & c);
    uint64_t t2 = sum0 + maj;
    h = g;
    g = f;
    f = e;
    e = d + t1;
    d = c;
    c = b;
    b = a;
    a = t1 + t2;
  }

  state[0] += a;
  state[1] += b;
  state[2] += c;
  state[3] += d;
  state[4] += e;
  state[5] += f;
  state[6] += g;
  state[7] += h;
}

} // namespace builtin
} // namespace crypto
