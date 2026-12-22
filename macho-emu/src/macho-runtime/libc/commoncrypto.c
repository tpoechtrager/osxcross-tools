/* CommonCrypto digests, HMAC, PBKDF2 and random bytes (CommonDigest.h, CommonHMAC.h, CommonKeyDerivation.h,
   CommonRandom.h). The contexts have the layout of the SDK headers. The functions compute on their own data, so
   this file is not compiled with emulibc.h (the scheduler may preempt a thread in it). CCDigest and the ccdigest_*
   functions are in corecrypto.c, the ciphers in commoncryptor.c. */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef uint32_t CC_LONG;
typedef uint64_t CC_LONG64;

typedef struct {
  CC_LONG A, B, C, D, Nl, Nh, data[16];
  int num;
} CC_MD5_CTX; /* CC_MD4_CTX has the same layout, with uint32_t num */

typedef struct {
  CC_LONG h0, h1, h2, h3, h4, Nl, Nh, data[16];
  int num;
} CC_SHA1_CTX;

typedef struct {
  CC_LONG count[2], hash[8], wbuf[16];
} CC_SHA256_CTX;

typedef struct {
  CC_LONG64 count[2], hash[8], wbuf[16];
} CC_SHA512_CTX;

extern void emu_sha1_compress(void* state, size_t nblocks, const void* data);
extern void emu_sha256_compress(void* state, size_t nblocks, const void* data);

#include "commoncrypto-tables.h"

#define ROTL32(x, n) (((x) << (n)) | ((x) >> (32 - (n))))
#define ROTR64(x, n) (((x) >> (n)) | ((x) << (64 - (n))))

static uint32_t load_le32(const unsigned char* p) {
  return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void store_le32(unsigned char* p, uint32_t v) {
  p[0] = (unsigned char)v;
  p[1] = (unsigned char)(v >> 8);
  p[2] = (unsigned char)(v >> 16);
  p[3] = (unsigned char)(v >> 24);
}

static void store_be32(unsigned char* p, uint32_t v) {
  p[0] = (unsigned char)(v >> 24);
  p[1] = (unsigned char)(v >> 16);
  p[2] = (unsigned char)(v >> 8);
  p[3] = (unsigned char)v;
}

static void store_be64(unsigned char* p, uint64_t v) {
  store_be32(p, (uint32_t)(v >> 32));
  store_be32(p + 4, (uint32_t)v);
}

static uint64_t load_be64(const unsigned char* p) {
  return (uint64_t)p[0] << 56 | (uint64_t)p[1] << 48 | (uint64_t)p[2] << 40 | (uint64_t)p[3] << 32 |
         (uint64_t)p[4] << 24 | (uint64_t)p[5] << 16 | (uint64_t)p[6] << 8 | p[7];
}

/* ---- MD4 and MD5 ---- */
static void md5_compress(void* st, size_t nblocks, const void* data) {
  static const unsigned char shift[4][4] = {{7, 12, 17, 22}, {5, 9, 14, 20}, {4, 11, 16, 23}, {6, 10, 15, 21}};
  uint32_t* h = st;
  const unsigned char* p = data;

  while (nblocks--) {
    uint32_t x[16], a = h[0], b = h[1], c = h[2], d = h[3];

    for (int i = 0; i < 16; i++)
      x[i] = load_le32(p + 4 * i);

    for (int i = 0; i < 64; i++) {
      uint32_t f;
      int g;

      if (i < 16) {
        f = (b & c) | (~b & d);
        g = i;
      } else if (i < 32) {
        f = (d & b) | (~d & c);
        g = (5 * i + 1) & 15;
      } else if (i < 48) {
        f = b ^ c ^ d;
        g = (3 * i + 5) & 15;
      } else {
        f = c ^ (b | ~d);
        g = (7 * i) & 15;
      }

      uint32_t t = d;

      d = c;
      c = b;
      b = b + ROTL32(a + f + md5_k[i] + x[g], shift[i >> 4][i & 3]);
      a = t;
    }

    h[0] += a;
    h[1] += b;
    h[2] += c;
    h[3] += d;
    p += 64;
  }
}

static void md4_compress(void* st, size_t nblocks, const void* data) {
  uint32_t* h = st;
  const unsigned char* p = data;

  while (nblocks--) {
    uint32_t x[16], a = h[0], b = h[1], c = h[2], d = h[3];

    for (int i = 0; i < 16; i++)
      x[i] = load_le32(p + 4 * i);

    for (int i = 0; i < 48; i++) {
      uint32_t f, k;
      int g, s;

      if (i < 16) {
        f = (b & c) | (~b & d);
        k = 0;
        g = i;
        s = (int[]){3, 7, 11, 19}[i & 3];
      } else if (i < 32) {
        f = (b & c) | (b & d) | (c & d);
        k = 0x5a827999;
        g = ((i & 3) << 2) | ((i - 16) >> 2);
        s = (int[]){3, 5, 9, 13}[i & 3];
      } else {
        static const unsigned char order[16] = {0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15};

        f = b ^ c ^ d;
        k = 0x6ed9eba1;
        g = order[i - 32];
        s = (int[]){3, 9, 11, 15}[i & 3];
      }

      uint32_t t = ROTL32(a + f + x[g] + k, s);

      a = d;
      d = c;
      c = b;
      b = t;
    }

    h[0] += a;
    h[1] += b;
    h[2] += c;
    h[3] += d;
    p += 64;
  }
}

/* ---- SHA-512 and SHA-384 ---- */
static void sha512_compress(void* st, size_t nblocks, const void* data) {
  uint64_t* h = st;
  const unsigned char* p = data;

  while (nblocks--) {
    uint64_t w[80], v[8];

    for (int i = 0; i < 16; i++)
      w[i] = load_be64(p + 8 * i);

    for (int i = 16; i < 80; i++) {
      uint64_t s0 = ROTR64(w[i - 15], 1) ^ ROTR64(w[i - 15], 8) ^ (w[i - 15] >> 7);
      uint64_t s1 = ROTR64(w[i - 2], 19) ^ ROTR64(w[i - 2], 61) ^ (w[i - 2] >> 6);

      w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }

    memcpy(v, h, sizeof v);

    for (int i = 0; i < 80; i++) {
      uint64_t e = v[4], a = v[0];
      uint64_t t1 = v[7] + (ROTR64(e, 14) ^ ROTR64(e, 18) ^ ROTR64(e, 41)) + ((e & v[5]) ^ (~e & v[6])) + sha512_k[i] + w[i];
      uint64_t t2 = (ROTR64(a, 28) ^ ROTR64(a, 34) ^ ROTR64(a, 39)) + ((a & v[1]) ^ (a & v[2]) ^ (v[1] & v[2]));

      v[7] = v[6];
      v[6] = v[5];
      v[5] = v[4];
      v[4] = v[3] + t1;
      v[3] = v[2];
      v[2] = v[1];
      v[1] = v[0];
      v[0] = t1 + t2;
    }

    for (int i = 0; i < 8; i++)
      h[i] += v[i];
    p += 128;
  }
}

/* ---- the buffering that all digests share ---- */

typedef void (*compress_fn)(void* state, size_t nblocks, const void* data);

/* Adds LEN bytes to the stream of BLOCK byte blocks; *TOTAL is the number of bytes before. */
static void block_update(void* state, compress_fn compress, unsigned char* buf, size_t block, uint64_t* total,
                         const void* data, size_t len) {
  const unsigned char* p = data;
  size_t num = (size_t)(*total % block);

  *total += len;

  if (num) {
    size_t take = block - num;

    if (take > len)
      take = len;
    memcpy(buf + num, p, take);
    p += take;
    len -= take;

    if (num + take < block)
      return;
    compress(state, 1, buf);
  }

  if (len >= block) {
    size_t n = len / block;

    compress(state, n, p);
    p += n * block;
    len -= n * block;
  }

  memcpy(buf, p, len);
}

/* Pads the last block: 0x80, zeros, the length in bits in LENLEN bytes. */
static void block_pad(void* state, compress_fn compress, unsigned char* buf, size_t block, uint64_t total,
                      int lenlen, int big_endian) {
  size_t num = (size_t)(total % block);
  uint64_t bits_lo = total << 3, bits_hi = total >> 61;

  buf[num++] = 0x80;

  if (num > block - lenlen) {
    memset(buf + num, 0, block - num);
    compress(state, 1, buf);
    num = 0;
  }

  memset(buf + num, 0, block - num);

  if (big_endian) {
    store_be64(buf + block - 8, bits_lo);

    if (lenlen == 16)
      store_be64(buf + block - 16, bits_hi);
  } else {
    store_le32(buf + block - 8, (uint32_t)bits_lo);
    store_le32(buf + block - 4, (uint32_t)(bits_lo >> 32));
  }

  compress(state, 1, buf);
}

/* ---- MD4, MD5 and SHA-1: the count of bits is in Nl (low) and Nh (high), the buffer is data ---- */

static uint64_t bits_to_bytes(CC_LONG nl, CC_LONG nh) {
  return ((uint64_t)nh << 32 | nl) >> 3;
}

static void bytes_to_bits(uint64_t bytes, CC_LONG* nl, CC_LONG* nh) {
  *nl = (CC_LONG)(bytes << 3);
  *nh = (CC_LONG)(bytes >> 29);
}

static int md_init(CC_MD5_CTX* c) {
  memset(c, 0, sizeof *c);
  c->A = 0x67452301;
  c->B = 0xefcdab89;
  c->C = 0x98badcfe;
  c->D = 0x10325476;
  return 1;
}

static int md_update(CC_MD5_CTX* c, compress_fn compress, const void* data, CC_LONG len) {
  uint64_t total = bits_to_bytes(c->Nl, c->Nh);

  block_update(&c->A, compress, (unsigned char*)c->data, 64, &total, data, len);
  bytes_to_bits(total, &c->Nl, &c->Nh);
  c->num = (int)(total % 64);
  return 1;
}

static int md_final(unsigned char* md, CC_MD5_CTX* c, compress_fn compress) {
  block_pad(&c->A, compress, (unsigned char*)c->data, 64, bits_to_bytes(c->Nl, c->Nh), 8, 0);

  store_le32(md, c->A);
  store_le32(md + 4, c->B);
  store_le32(md + 8, c->C);
  store_le32(md + 12, c->D);
  c->num = 0;
  return 1;
}

int CC_MD5_Init(CC_MD5_CTX* c) {
  return md_init(c);
}

int CC_MD5_Update(CC_MD5_CTX* c, const void* data, CC_LONG len) {
  return md_update(c, md5_compress, data, len);
}

int CC_MD5_Final(unsigned char* md, CC_MD5_CTX* c) {
  return md_final(md, c, md5_compress);
}

unsigned char* CC_MD5(const void* data, CC_LONG len, unsigned char* md) {
  CC_MD5_CTX c;

  CC_MD5_Init(&c);
  CC_MD5_Update(&c, data, len);
  CC_MD5_Final(md, &c);
  return md;
}

/* MD5Init, MD5Update and MD5Final of COMMON_DIGEST_FOR_RFC_1321 */
void MD5Final(unsigned char* md, CC_MD5_CTX* c) {
  CC_MD5_Final(md, c);
}

int CC_MD4_Init(CC_MD5_CTX* c) {
  return md_init(c);
}

int CC_MD4_Update(CC_MD5_CTX* c, const void* data, CC_LONG len) {
  return md_update(c, md4_compress, data, len);
}

int CC_MD4_Final(unsigned char* md, CC_MD5_CTX* c) {
  return md_final(md, c, md4_compress);
}

unsigned char* CC_MD4(const void* data, CC_LONG len, unsigned char* md) {
  CC_MD5_CTX c;

  CC_MD4_Init(&c);
  CC_MD4_Update(&c, data, len);
  CC_MD4_Final(md, &c);
  return md;
}

int CC_SHA1_Init(CC_SHA1_CTX* c) {
  memset(c, 0, sizeof *c);
  c->h0 = 0x67452301;
  c->h1 = 0xefcdab89;
  c->h2 = 0x98badcfe;
  c->h3 = 0x10325476;
  c->h4 = 0xc3d2e1f0;
  return 1;
}

int CC_SHA1_Update(CC_SHA1_CTX* c, const void* data, CC_LONG len) {
  uint64_t total = bits_to_bytes(c->Nl, c->Nh);

  block_update(&c->h0, emu_sha1_compress, (unsigned char*)c->data, 64, &total, data, len);
  bytes_to_bits(total, &c->Nl, &c->Nh);
  c->num = (int)(total % 64);
  return 1;
}

int CC_SHA1_Final(unsigned char* md, CC_SHA1_CTX* c) {
  block_pad(&c->h0, emu_sha1_compress, (unsigned char*)c->data, 64, bits_to_bytes(c->Nl, c->Nh), 8, 1);

  for (int i = 0; i < 5; i++)
    store_be32(md + 4 * i, (&c->h0)[i]);
  c->num = 0;
  return 1;
}

unsigned char* CC_SHA1(const void* data, CC_LONG len, unsigned char* md) {
  CC_SHA1_CTX c;

  CC_SHA1_Init(&c);
  CC_SHA1_Update(&c, data, len);
  CC_SHA1_Final(md, &c);
  return md;
}

/* ---- SHA-224 and SHA-256: count[0] and count[1] are the low and high 32 bits of the number of bytes ---- */

static int sha256_init_with(CC_SHA256_CTX* c, const uint32_t* iv) {
  memset(c, 0, sizeof *c);
  memcpy(c->hash, iv, sizeof c->hash);
  return 1;
}

int CC_SHA256_Init(CC_SHA256_CTX* c) {
  static const uint32_t iv[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};

  return sha256_init_with(c, iv);
}

int CC_SHA224_Init(CC_SHA256_CTX* c) {
  static const uint32_t iv[8] = {0xc1059ed8, 0x367cd507, 0x3070dd17, 0xf70e5939,
                                 0xffc00b31, 0x68581511, 0x64f98fa7, 0xbefa4fa4};

  return sha256_init_with(c, iv);
}

int CC_SHA256_Update(CC_SHA256_CTX* c, const void* data, CC_LONG len) {
  uint64_t total = (uint64_t)c->count[1] << 32 | c->count[0];

  block_update(c->hash, emu_sha256_compress, (unsigned char*)c->wbuf, 64, &total, data, len);
  c->count[0] = (CC_LONG)total;
  c->count[1] = (CC_LONG)(total >> 32);
  return 1;
}

int CC_SHA224_Update(CC_SHA256_CTX* c, const void* data, CC_LONG len) {
  return CC_SHA256_Update(c, data, len);
}

static int sha256_final_n(unsigned char* md, CC_SHA256_CTX* c, int words) {
  block_pad(c->hash, emu_sha256_compress, (unsigned char*)c->wbuf, 64, (uint64_t)c->count[1] << 32 | c->count[0], 8, 1);

  for (int i = 0; i < words; i++)
    store_be32(md + 4 * i, c->hash[i]);
  return 1;
}

int CC_SHA256_Final(unsigned char* md, CC_SHA256_CTX* c) {
  return sha256_final_n(md, c, 8);
}

int CC_SHA224_Final(unsigned char* md, CC_SHA256_CTX* c) {
  return sha256_final_n(md, c, 7);
}

unsigned char* CC_SHA256(const void* data, CC_LONG len, unsigned char* md) {
  CC_SHA256_CTX c;

  CC_SHA256_Init(&c);
  CC_SHA256_Update(&c, data, len);
  CC_SHA256_Final(md, &c);
  return md;
}

unsigned char* CC_SHA224(const void* data, CC_LONG len, unsigned char* md) {
  CC_SHA256_CTX c;

  CC_SHA224_Init(&c);
  CC_SHA224_Update(&c, data, len);
  CC_SHA224_Final(md, &c);
  return md;
}

/* ---- SHA-384 and SHA-512: count[0] is the number of bytes ---- */

int CC_SHA512_Init(CC_SHA512_CTX* c) {
  memset(c, 0, sizeof *c);
  memcpy(c->hash, sha512_init, sizeof c->hash);
  return 1;
}

int CC_SHA384_Init(CC_SHA512_CTX* c) {
  memset(c, 0, sizeof *c);
  memcpy(c->hash, sha384_init, sizeof c->hash);
  return 1;
}

int CC_SHA512_Update(CC_SHA512_CTX* c, const void* data, CC_LONG len) {
  block_update(c->hash, sha512_compress, (unsigned char*)c->wbuf, 128, &c->count[0], data, len);
  return 1;
}

int CC_SHA384_Update(CC_SHA512_CTX* c, const void* data, CC_LONG len) {
  return CC_SHA512_Update(c, data, len);
}

static int sha512_final_n(unsigned char* md, CC_SHA512_CTX* c, int words) {
  block_pad(c->hash, sha512_compress, (unsigned char*)c->wbuf, 128, c->count[0], 16, 1);

  for (int i = 0; i < words; i++)
    store_be64(md + 8 * i, c->hash[i]);
  return 1;
}

int CC_SHA512_Final(unsigned char* md, CC_SHA512_CTX* c) {
  return sha512_final_n(md, c, 8);
}

int CC_SHA384_Final(unsigned char* md, CC_SHA512_CTX* c) {
  return sha512_final_n(md, c, 6);
}

unsigned char* CC_SHA512(const void* data, CC_LONG len, unsigned char* md) {
  CC_SHA512_CTX c;

  CC_SHA512_Init(&c);
  CC_SHA512_Update(&c, data, len);
  CC_SHA512_Final(md, &c);
  return md;
}

unsigned char* CC_SHA384(const void* data, CC_LONG len, unsigned char* md) {
  CC_SHA512_CTX c;

  CC_SHA384_Init(&c);
  CC_SHA384_Update(&c, data, len);
  CC_SHA384_Final(md, &c);
  return md;
}

/* ---- HMAC ---- */

/* The algorithms in the order of CCHmacAlgorithm. */
enum { HMAC_SHA1, HMAC_MD5, HMAC_SHA256, HMAC_SHA384, HMAC_SHA512, HMAC_SHA224, HMAC_COUNT };

typedef union {
  CC_MD5_CTX md5;
  CC_SHA1_CTX sha1;
  CC_SHA256_CTX sha256;
  CC_SHA512_CTX sha512;
} digest_ctx;

struct hmac_alg {
  size_t block, size;
  void (*init)(digest_ctx*);
  void (*update)(digest_ctx*, const void*, size_t);
  void (*final)(unsigned char*, digest_ctx*);
};

#define HMAC_ALG(name, ctx, I, U, F)                                                     \
  static void name##_init(digest_ctx* c) { I(&c->ctx); }                                 \
  static void name##_update(digest_ctx* c, const void* d, size_t n) { U(&c->ctx, d, n); } \
  static void name##_final(unsigned char* md, digest_ctx* c) { F(md, &c->ctx); }

HMAC_ALG(h_sha1, sha1, CC_SHA1_Init, CC_SHA1_Update, CC_SHA1_Final)
HMAC_ALG(h_md5, md5, CC_MD5_Init, CC_MD5_Update, CC_MD5_Final)
HMAC_ALG(h_sha256, sha256, CC_SHA256_Init, CC_SHA256_Update, CC_SHA256_Final)
HMAC_ALG(h_sha384, sha512, CC_SHA384_Init, CC_SHA384_Update, CC_SHA384_Final)
HMAC_ALG(h_sha512, sha512, CC_SHA512_Init, CC_SHA512_Update, CC_SHA512_Final)
HMAC_ALG(h_sha224, sha256, CC_SHA224_Init, CC_SHA224_Update, CC_SHA224_Final)

static const struct hmac_alg hmac_algs[HMAC_COUNT] = {
    {64, 20, h_sha1_init, h_sha1_update, h_sha1_final},       {64, 16, h_md5_init, h_md5_update, h_md5_final},
    {64, 32, h_sha256_init, h_sha256_update, h_sha256_final}, {128, 48, h_sha384_init, h_sha384_update, h_sha384_final},
    {128, 64, h_sha512_init, h_sha512_update, h_sha512_final}, {64, 28, h_sha224_init, h_sha224_update, h_sha224_final}};

/* The CCHmacContext of the SDK is 96 words (384 bytes): the algorithm, the running inner digest and the outer key
   block (up to 128 bytes). */
typedef struct {
  uint32_t alg;
  unsigned char okey[128];
  digest_ctx inner;
} hmac_ctx;

typedef char hmac_ctx_fits[sizeof(hmac_ctx) <= 96 * sizeof(uint32_t) ? 1 : -1];

/* The caller's context is aligned to 4 bytes only, the digest contexts need 8 on some ABIs. */
static void hmac_init(hmac_ctx* h, uint32_t algorithm, const void* key, size_t keyLength) {
  unsigned char k[128], ikey[128];
  const struct hmac_alg* a = &hmac_algs[algorithm];
  digest_ctx d;

  h->alg = algorithm;
  memset(k, 0, sizeof k);

  if (keyLength > a->block) {
    a->init(&d);
    a->update(&d, key, keyLength);
    a->final(k, &d);
  } else if (keyLength) {
    memcpy(k, key, keyLength);
  }

  for (size_t i = 0; i < a->block; i++) {
    ikey[i] = k[i] ^ 0x36;
    h->okey[i] = k[i] ^ 0x5c;
  }

  a->init(&h->inner);
  a->update(&h->inner, ikey, a->block);
}

static void hmac_final(hmac_ctx* h, void* macOut) {
  const struct hmac_alg* a = &hmac_algs[h->alg];
  unsigned char inner[64];
  digest_ctx d;

  a->final(inner, &h->inner);
  a->init(&d);
  a->update(&d, h->okey, a->block);
  a->update(&d, inner, a->size);
  a->final(macOut, &d);
}

void CCHmacInit(void* ctx, uint32_t algorithm, const void* key, size_t keyLength) {
  hmac_ctx h;

  if (algorithm >= HMAC_COUNT)
    return;
  hmac_init(&h, algorithm, key, keyLength);
  memcpy(ctx, &h, sizeof h);
}

void CCHmacUpdate(void* ctx, const void* data, size_t dataLength) {
  hmac_ctx h;

  memcpy(&h, ctx, sizeof h);
  hmac_algs[h.alg].update(&h.inner, data, dataLength);
  memcpy(ctx, &h, sizeof h);
}

void CCHmacFinal(void* ctx, void* macOut) {
  hmac_ctx h;

  memcpy(&h, ctx, sizeof h);
  hmac_final(&h, macOut);
}

void CCHmac(uint32_t algorithm, const void* key, size_t keyLength, const void* data, size_t dataLength, void* macOut) {
  hmac_ctx h;

  if (algorithm >= HMAC_COUNT)
    return;
  hmac_init(&h, algorithm, key, keyLength);
  hmac_algs[algorithm].update(&h.inner, data, dataLength);
  hmac_final(&h, macOut);
}

/* ---- PBKDF2 and random bytes ---- */

enum { kCCSuccess = 0, kCCParamError = -4300, kCCUnimplemented = -4305, kCCCallSequenceError = -4309 };

/* The PRFs of CCPseudoRandomAlgorithm: kCCPRFHmacAlgSHA1 = 1, SHA224, SHA256, SHA384, SHA512. */
static int prf_to_hmac(uint32_t prf) {
  static const int map[] = {-1, HMAC_SHA1, HMAC_SHA224, HMAC_SHA256, HMAC_SHA384, HMAC_SHA512};

  return prf < sizeof map / sizeof map[0] ? map[prf] : -1;
}

int CCKeyDerivationPBKDF(uint32_t algorithm, const char* password, size_t passwordLen, const uint8_t* salt,
                         size_t saltLen, uint32_t prf, unsigned rounds, uint8_t* derivedKey, size_t derivedKeyLen) {
  int alg = prf_to_hmac(prf);

  if (algorithm != 2 || alg < 0 || !derivedKey || !derivedKeyLen || !rounds || (saltLen && !salt) ||
      (passwordLen && !password))
    return kCCParamError;

  size_t hlen = hmac_algs[alg].size;
  hmac_ctx base, h;
  unsigned char u[64], t[64], ctr[4];

  hmac_init(&base, (uint32_t)alg, password, passwordLen);

  for (uint32_t block = 1; derivedKeyLen; block++) {
    store_be32(ctr, block);
    h = base;
    hmac_algs[alg].update(&h.inner, salt, saltLen);
    hmac_algs[alg].update(&h.inner, ctr, 4);
    hmac_final(&h, u);
    memcpy(t, u, hlen);

    for (unsigned i = 1; i < rounds; i++) {
      h = base;
      hmac_algs[alg].update(&h.inner, u, hlen);
      hmac_final(&h, u);

      for (size_t j = 0; j < hlen; j++)
        t[j] ^= u[j];
    }

    size_t n = derivedKeyLen < hlen ? derivedKeyLen : hlen;

    memcpy(derivedKey, t, n);
    derivedKey += n;
    derivedKeyLen -= n;
  }

  return kCCSuccess;
}

extern void arc4random_buf(void* buf, size_t n);

int CCRandomGenerateBytes(void* bytes, size_t count) {
  arc4random_buf(bytes, count);
  return kCCSuccess;
}
