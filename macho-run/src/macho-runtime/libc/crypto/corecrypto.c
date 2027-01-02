/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The digests of corecrypto and CommonCrypto that Xcode's ld and libcodedirectory use for the hashes of a code
   signature: SHA-1 and SHA-256 through ccdigest_info, as the inline functions of corecrypto expect it (the context
   is the state, a 64 bit count of bits, one block of input and the number of bytes in it), and CCDigest. */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

struct ccdigest_info {
  size_t output_size;
  size_t state_size;
  size_t block_size;
  size_t oid_size;
  const unsigned char* oid;
  const void* initial_state;
  void (*compress)(void* state, size_t nblocks, const void* data);
  void (*final)(const struct ccdigest_info* di, void* ctx, unsigned char* digest);
};

#include "sha.h"

static void store_be32(unsigned char* p, uint32_t v) {
  p[0] = (unsigned char)(v >> 24);
  p[1] = (unsigned char)(v >> 16);
  p[2] = (unsigned char)(v >> 8);
  p[3] = (unsigned char)v;
}

/* The initial states. */
static const uint32_t sha256_init[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                        0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};

static const uint32_t sha1_init[5] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0};

/* ---- the context of ccdigest ---- */
/* state[state_size], uint64_t nbits, unsigned char data[block_size], unsigned int num: ccdigest_ctx_size of corecrypto. */
static unsigned char* ctx_nbits(const struct ccdigest_info* di, void* ctx) { /* a uint64_t, not aligned */
  return (unsigned char*)ctx + di->state_size;
}

static unsigned char* ctx_data(const struct ccdigest_info* di, void* ctx) {
  return (unsigned char*)ctx + di->state_size + sizeof(uint64_t);
}

static unsigned* ctx_num(const struct ccdigest_info* di, void* ctx) {
  return (unsigned*)((unsigned char*)ctx + di->state_size + sizeof(uint64_t) + di->block_size);
}

void ccdigest_init(const struct ccdigest_info* di, void* ctx) {
  memcpy(ctx, di->initial_state, di->state_size);
  memset(ctx_nbits(di, ctx), 0, sizeof(uint64_t));
  *ctx_num(di, ctx) = 0;
}

void ccdigest_update(const struct ccdigest_info* di, void* ctx, size_t len, const void* data) {
  const unsigned char* p = data;
  unsigned char* buf = ctx_data(di, ctx);
  unsigned* num = ctx_num(di, ctx);
  uint64_t nbits;

  memcpy(&nbits, ctx_nbits(di, ctx), sizeof nbits); /* the field follows a state that need not align it */
  nbits += (uint64_t)len * 8;
  memcpy(ctx_nbits(di, ctx), &nbits, sizeof nbits);

  while (len) {
    if (*num == 0 && len >= di->block_size) {
      size_t n = len / di->block_size;

      di->compress(ctx, n, p);
      p += n * di->block_size;
      len -= n * di->block_size;
      continue;
    }

    size_t take = di->block_size - *num;

    if (take > len)
      take = len;
    memcpy(buf + *num, p, take);
    *num += (unsigned)take;
    p += take;
    len -= take;

    if (*num == di->block_size) {
      di->compress(ctx, 1, buf);
      *num = 0;
    }
  }
}

/* Padding: 0x80, zeros, the length in bits as 64 bit big-endian, to a multiple of the block size. */
static void digest_final(const struct ccdigest_info* di, void* ctx, unsigned char* digest) {
  unsigned char* buf = ctx_data(di, ctx);
  unsigned* num = ctx_num(di, ctx);
  uint64_t nbits;

  memcpy(&nbits, ctx_nbits(di, ctx), sizeof nbits);
  buf[(*num)++] = 0x80;

  if (*num > di->block_size - 8) {
    memset(buf + *num, 0, di->block_size - *num);
    di->compress(ctx, 1, buf);
    *num = 0;
  }

  memset(buf + *num, 0, di->block_size - 8 - *num);
  store_be32(buf + di->block_size - 8, (uint32_t)(nbits >> 32));
  store_be32(buf + di->block_size - 4, (uint32_t)nbits);
  di->compress(ctx, 1, buf);
  *num = 0;

  for (size_t i = 0; i < di->output_size / 4; i++)
    store_be32(digest + 4 * i, ((uint32_t*)ctx)[i]);
}

/* The DER of the OID (the length byte first, as corecrypto has it): 2.16.840.1.101.3.4.2.1 and 1.3.14.3.2.26. */
static const unsigned char sha256_oid[] = {0x06, 0x09, 0x60, 0x86, 0x48, 0x01, 0x65, 0x03, 0x04, 0x02, 0x01};
static const unsigned char sha1_oid[] = {0x06, 0x05, 0x2b, 0x0e, 0x03, 0x02, 0x1a};

static const struct ccdigest_info sha256_info = {32, 32, 64, sizeof sha256_oid, sha256_oid,
                                                 sha256_init, mrun_sha256_compress, digest_final};
static const struct ccdigest_info sha1_info = {20, 20, 64, sizeof sha1_oid, sha1_oid,
                                               sha1_init, mrun_sha1_compress, digest_final};

const struct ccdigest_info* ccsha256_di(void) {
  return &sha256_info;
}

const struct ccdigest_info* ccsha1_di(void) {
  return &sha1_info;
}

/* CCDigest(algorithm, data, length, output): kCCDigestSHA1 is 8 and kCCDigestSHA256 is 10. The result is 0, or
   kCCParamError (-4300) for an algorithm that is not here. */
int CCDigest(int algorithm, const void* data, size_t len, unsigned char* out) {
  const struct ccdigest_info* di = algorithm == 8 ? &sha1_info : algorithm == 10 ? &sha256_info : 0;
  uint64_t ctx[(32 + 8 + 64 + 4 + 7) / 8];

  if (!di)
    return -4300;
  ccdigest_init(di, ctx);
  ccdigest_update(di, ctx, len, data);
  di->final(di, ctx, out);
  return 0;
}
