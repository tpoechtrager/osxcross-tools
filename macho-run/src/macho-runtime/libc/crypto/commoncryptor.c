/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* CommonCryptor.h: AES, DES, 3DES and RC4 in ECB, CBC, CFB, CFB8, CTR and OFB mode, with PKCS7 padding for ECB and
   CBC. CAST, RC2 and Blowfish are not implemented (kCCUnimplemented). The behavior at the edges (how much output
   an update gives, the sizes that CCCryptorGetOutputLength reports, the error codes) follows libSystem of macOS 26,
   measured with tests/selftest/commoncrypto-cryptor.c. */
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum {
  kCCSuccess = 0,
  kCCParamError = -4300,
  kCCBufferTooSmall = -4301,
  kCCMemoryFailure = -4302,
  kCCAlignmentError = -4303,
  kCCUnimplemented = -4305,
  kCCUnspecifiedError = -4308,
  kCCKeySizeError = -4310
};
enum { kCCEncrypt = 0, kCCDecrypt = 1 };
enum { ALG_AES = 0, ALG_DES, ALG_3DES, ALG_CAST, ALG_RC4, ALG_RC2, ALG_BLOWFISH };
enum { MODE_ECB = 1, MODE_CBC = 2, MODE_CFB = 3, MODE_CTR = 4, MODE_OFB = 7, MODE_RC4 = 9, MODE_CFB8 = 10, MODE_GCM = 11 };
enum { kCCOptionPKCS7Padding = 1, kCCOptionECBMode = 2 };

#include "commoncrypto-tables.h"

/* ---- AES ---- */
typedef struct {
  unsigned char rk[15 * 16];
  int rounds;
} aes_key;

static unsigned char xtime(unsigned char x) {
  return (unsigned char)((x << 1) ^ ((x & 0x80) ? 0x1b : 0));
}

static unsigned char gmul(unsigned char a, unsigned char b) {
  unsigned char r = 0;

  while (b) {
    if (b & 1)
      r ^= a;
    a = xtime(a);
    b >>= 1;
  }

  return r;
}

static void aes_expand(aes_key* k, const unsigned char* key, size_t len) {
  int nk = (int)len / 4;
  int total = 4 * ((int)(len / 4) + 7);
  unsigned char rcon = 1;

  k->rounds = nk + 6;
  memcpy(k->rk, key, len);

  for (int i = nk; i < total; i++) {
    unsigned char t[4];

    memcpy(t, k->rk + 4 * (i - 1), 4);

    if (i % nk == 0) {
      unsigned char u = t[0];

      t[0] = (unsigned char)(aes_sbox[t[1]] ^ rcon);
      t[1] = aes_sbox[t[2]];
      t[2] = aes_sbox[t[3]];
      t[3] = aes_sbox[u];
      rcon = xtime(rcon);
    } else if (nk > 6 && i % nk == 4) {
      for (int j = 0; j < 4; j++)
        t[j] = aes_sbox[t[j]];
    }

    for (int j = 0; j < 4; j++)
      k->rk[4 * i + j] = k->rk[4 * (i - nk) + j] ^ t[j];
  }
}

static void aes_encrypt_block(const void* kp, const unsigned char* in, unsigned char* out) {
  const aes_key* k = kp;
  unsigned char s[16], t[16];

  for (int i = 0; i < 16; i++)
    s[i] = in[i] ^ k->rk[i];

  for (int r = 1; r <= k->rounds; r++) {
    for (int c = 0; c < 4; c++)
      for (int row = 0; row < 4; row++)
        t[4 * c + row] = aes_sbox[s[4 * ((c + row) & 3) + row]];

    if (r < k->rounds) {
      for (int c = 0; c < 4; c++) {
        unsigned char* p = t + 4 * c;
        unsigned char a0 = p[0], a1 = p[1], a2 = p[2], a3 = p[3];

        p[0] = (unsigned char)(xtime(a0) ^ xtime(a1) ^ a1 ^ a2 ^ a3);
        p[1] = (unsigned char)(a0 ^ xtime(a1) ^ xtime(a2) ^ a2 ^ a3);
        p[2] = (unsigned char)(a0 ^ a1 ^ xtime(a2) ^ xtime(a3) ^ a3);
        p[3] = (unsigned char)(xtime(a0) ^ a0 ^ a1 ^ a2 ^ xtime(a3));
      }
    }

    for (int i = 0; i < 16; i++)
      s[i] = t[i] ^ k->rk[16 * r + i];
  }

  memcpy(out, s, 16);
}

static void aes_decrypt_block(const void* kp, const unsigned char* in, unsigned char* out) {
  const aes_key* k = kp;
  unsigned char s[16], t[16];

  for (int i = 0; i < 16; i++)
    s[i] = in[i] ^ k->rk[16 * k->rounds + i];

  for (int r = k->rounds - 1; r >= 0; r--) {
    for (int c = 0; c < 4; c++)
      for (int row = 0; row < 4; row++)
        t[4 * ((c + row) & 3) + row] = aes_inv_sbox[s[4 * c + row]];

    for (int i = 0; i < 16; i++)
      t[i] ^= k->rk[16 * r + i];

    if (r > 0) {
      for (int c = 0; c < 4; c++) {
        unsigned char* p = t + 4 * c;
        unsigned char a0 = p[0], a1 = p[1], a2 = p[2], a3 = p[3];

        p[0] = (unsigned char)(gmul(a0, 14) ^ gmul(a1, 11) ^ gmul(a2, 13) ^ gmul(a3, 9));
        p[1] = (unsigned char)(gmul(a0, 9) ^ gmul(a1, 14) ^ gmul(a2, 11) ^ gmul(a3, 13));
        p[2] = (unsigned char)(gmul(a0, 13) ^ gmul(a1, 9) ^ gmul(a2, 14) ^ gmul(a3, 11));
        p[3] = (unsigned char)(gmul(a0, 11) ^ gmul(a1, 13) ^ gmul(a2, 9) ^ gmul(a3, 14));
      }
    }

    memcpy(s, t, 16);
  }

  memcpy(out, s, 16);
}

/* ---- DES ---- */
static const unsigned char des_ip[64] = {58, 50, 42, 34, 26, 18, 10, 2, 60, 52, 44, 36, 28, 20, 12, 4,
                                         62, 54, 46, 38, 30, 22, 14, 6, 64, 56, 48, 40, 32, 24, 16, 8,
                                         57, 49, 41, 33, 25, 17, 9,  1, 59, 51, 43, 35, 27, 19, 11, 3,
                                         61, 53, 45, 37, 29, 21, 13, 5, 63, 55, 47, 39, 31, 23, 15, 7};
static const unsigned char des_fp[64] = {40, 8, 48, 16, 56, 24, 64, 32, 39, 7, 47, 15, 55, 23, 63, 31,
                                         38, 6, 46, 14, 54, 22, 62, 30, 37, 5, 45, 13, 53, 21, 61, 29,
                                         36, 4, 44, 12, 52, 20, 60, 28, 35, 3, 43, 11, 51, 19, 59, 27,
                                         34, 2, 42, 10, 50, 18, 58, 26, 33, 1, 41, 9,  49, 17, 57, 25};
static const unsigned char des_e[48] = {32, 1,  2,  3,  4,  5,  4,  5,  6,  7,  8,  9,  8,  9,  10, 11,
                                        12, 13, 12, 13, 14, 15, 16, 17, 16, 17, 18, 19, 20, 21, 20, 21,
                                        22, 23, 24, 25, 24, 25, 26, 27, 28, 29, 28, 29, 30, 31, 32, 1};
static const unsigned char des_p[32] = {16, 7, 20, 21, 29, 12, 28, 17, 1,  15, 23, 26, 5,  18, 31, 10,
                                        2,  8, 24, 14, 32, 27, 3,  9,  19, 13, 30, 6,  22, 11, 4,  25};
static const unsigned char des_pc1[56] = {57, 49, 41, 33, 25, 17, 9,  1,  58, 50, 42, 34, 26, 18,
                                          10, 2,  59, 51, 43, 35, 27, 19, 11, 3,  60, 52, 44, 36,
                                          63, 55, 47, 39, 31, 23, 15, 7,  62, 54, 46, 38, 30, 22,
                                          14, 6,  61, 53, 45, 37, 29, 21, 13, 5,  28, 20, 12, 4};
static const unsigned char des_pc2[48] = {14, 17, 11, 24, 1,  5,  3,  28, 15, 6,  21, 10, 23, 19, 12, 4,
                                          26, 8,  16, 7,  27, 20, 13, 2,  41, 52, 31, 37, 47, 55, 30, 40,
                                          51, 45, 33, 48, 44, 49, 39, 56, 34, 53, 46, 42, 50, 36, 29, 32};
static const unsigned char des_shifts[16] = {1, 1, 2, 2, 2, 2, 2, 2, 1, 2, 2, 2, 2, 2, 2, 1};
static const unsigned char des_s[8][64] = {
    {14, 4,  13, 1, 2,  15, 11, 8,  3,  10, 6,  12, 5,  9,  0, 7,  0,  15, 7,  4,  14, 2,  13, 1,  10, 6,
     12, 11, 9,  5, 3,  8,  4,  1,  14, 8,  13, 6,  2,  11, 15, 12, 9,  7,  3,  10, 5,  0,  15, 12, 8,  2,
     4,  9,  1,  7, 5,  11, 3,  14, 10, 0,  6,  13},
    {15, 1,  8,  14, 6,  11, 3,  4,  9,  7, 2,  13, 12, 0, 5,  10, 3,  13, 4,  7,  15, 2,  8,  14, 12, 0,
     1,  10, 6,  9,  11, 5,  0,  14, 7,  11, 10, 4,  13, 1, 5,  8,  12, 6,  9,  3,  2,  15, 13, 8,  10, 1,
     3,  15, 4,  2,  11, 6,  7,  12, 0,  5,  14, 9},
    {10, 0,  9,  14, 6, 3,  15, 5,  1,  13, 12, 7,  11, 4,  2,  8,  13, 7,  0,  9,  3,  4,  6,  10, 2,  8,
     5,  14, 12, 11, 15, 1, 13, 6,  4,  9,  8,  15, 3,  0,  11, 1,  2,  12, 5,  10, 14, 7,  1,  10, 13, 0,
     6,  9,  8,  7,  4,  15, 14, 3,  11, 5,  2,  12},
    {7,  13, 14, 3, 0,  6,  9,  10, 1,  2, 8, 5,  11, 12, 4,  15, 13, 8,  11, 5,  6,  15, 0,  3,  4,  7,
     2,  12, 1,  10, 14, 9, 10, 6,  9,  0, 12, 11, 7,  13, 15, 1,  3,  14, 5,  2,  8,  4,  3,  15, 0,  6,
     10, 1,  13, 8,  9,  4, 5,  11, 12, 7, 2,  14},
    {2,  12, 4,  1,  7,  10, 11, 6,  8,  5,  3,  15, 13, 0, 14, 9,  14, 11, 2,  12, 4,  7,  13, 1,  5,  0,
     15, 10, 3,  9,  8,  6,  4,  2,  1,  11, 10, 13, 7,  8, 15, 9,  12, 5,  6,  3,  0,  14, 11, 8,  12, 7,
     1,  14, 2,  13, 6,  15, 0,  9,  10, 4,  5,  3},
    {12, 1,  10, 15, 9, 2,  6,  8,  0,  13, 3,  4,  14, 7,  5,  11, 10, 15, 4,  2,  7,  12, 9,  5,  6,  1,
     13, 14, 0,  11, 3, 8,  9,  14, 15, 5,  2,  8,  12, 3,  7,  0,  4,  10, 1,  13, 11, 6,  4,  3,  2,  12,
     9,  5,  15, 10, 11, 14, 1, 7,  6,  0,  8,  13},
    {4,  11, 2,  14, 15, 0, 8,  13, 3,  12, 9, 7,  5,  10, 6, 1,  13, 0,  11, 7,  4,  9,  1,  10, 14, 3,
     5,  12, 2,  15, 8,  6, 1,  4,  11, 13, 12, 3,  7,  14, 10, 15, 6,  8,  0,  5,  9,  2,  6,  11, 13, 8,
     1,  4,  10, 7,  9,  5, 0,  15, 14, 2,  3,  12},
    {13, 2,  8,  4, 6,  15, 11, 1,  10, 9,  3,  14, 5,  0,  12, 7,  1,  15, 13, 8,  10, 3,  7,  4,  12, 5,
     6,  11, 0,  14, 9, 2,  7,  11, 4,  1,  9,  12, 14, 2,  0,  6,  10, 13, 15, 3,  5,  8,  2,  1,  14, 7,
     4,  10, 8,  13, 15, 12, 9, 0,  3,  5,  6,  11}};

/* A permutation: bit 1 is the most significant of the NIN bit input. */
static uint64_t permute(uint64_t in, const unsigned char* table, int nout, int nin) {
  uint64_t out = 0;

  for (int i = 0; i < nout; i++)
    out = (out << 1) | ((in >> (nin - table[i])) & 1);

  return out;
}

typedef struct {
  uint64_t sub[16]; /* 48 bit round keys */
} des_key;

static void des_expand(des_key* k, const unsigned char* key) {
  uint64_t v = 0;

  for (int i = 0; i < 8; i++)
    v = v << 8 | key[i];

  uint64_t cd = permute(v, des_pc1, 56, 64);
  uint32_t c = (uint32_t)(cd >> 28) & 0xfffffff, d = (uint32_t)cd & 0xfffffff;

  for (int r = 0; r < 16; r++) {
    for (int s = 0; s < des_shifts[r]; s++) {
      c = ((c << 1) | (c >> 27)) & 0xfffffff;
      d = ((d << 1) | (d >> 27)) & 0xfffffff;
    }

    k->sub[r] = permute((uint64_t)c << 28 | d, des_pc2, 48, 56);
  }
}

static uint32_t des_f(uint32_t r, uint64_t k) {
  uint64_t x = permute(r, des_e, 48, 32) ^ k;
  uint32_t out = 0;

  for (int i = 0; i < 8; i++) {
    unsigned six = (unsigned)(x >> (42 - 6 * i)) & 0x3f;
    unsigned row = ((six >> 4) & 2) | (six & 1), col = (six >> 1) & 15;

    out = out << 4 | des_s[i][row * 16 + col];
  }

  return (uint32_t)permute(out, des_p, 32, 32);
}

static uint64_t des_block(const des_key* k, uint64_t v, int decrypt) {
  v = permute(v, des_ip, 64, 64);
  uint32_t l = (uint32_t)(v >> 32), r = (uint32_t)v;

  for (int i = 0; i < 16; i++) {
    uint32_t t = r;

    r = l ^ des_f(r, k->sub[decrypt ? 15 - i : i]);
    l = t;
  }

  return permute((uint64_t)r << 32 | l, des_fp, 64, 64);
}

static uint64_t load64(const unsigned char* p) {
  uint64_t v = 0;

  for (int i = 0; i < 8; i++)
    v = v << 8 | p[i];
  return v;
}

static void store64(unsigned char* p, uint64_t v) {
  for (int i = 7; i >= 0; i--, v >>= 8)
    p[i] = (unsigned char)v;
}

static void des_encrypt_block(const void* kp, const unsigned char* in, unsigned char* out) {
  store64(out, des_block(kp, load64(in), 0));
}

static void des_decrypt_block(const void* kp, const unsigned char* in, unsigned char* out) {
  store64(out, des_block(kp, load64(in), 1));
}

/* 3DES: encrypt with K1, decrypt with K2, encrypt with K3. */
static void tdes_encrypt_block(const void* kp, const unsigned char* in, unsigned char* out) {
  const des_key* k = kp;

  store64(out, des_block(k + 2, des_block(k + 1, des_block(k, load64(in), 0), 1), 0));
}

static void tdes_decrypt_block(const void* kp, const unsigned char* in, unsigned char* out) {
  const des_key* k = kp;

  store64(out, des_block(k, des_block(k + 1, des_block(k + 2, load64(in), 1), 0), 1));
}

/* ---- RC4 ---- */
typedef struct {
  unsigned char s[256];
  unsigned char i, j;
} rc4_key;

static void rc4_expand(rc4_key* k, const unsigned char* key, size_t len) {
  unsigned char j = 0;

  for (int i = 0; i < 256; i++)
    k->s[i] = (unsigned char)i;

  for (int i = 0; i < 256; i++) {
    unsigned char t = k->s[i];

    j = (unsigned char)(j + t + key[i % len]);
    k->s[i] = k->s[j];
    k->s[j] = t;
  }

  k->i = k->j = 0;
}

static void rc4_crypt(rc4_key* k, const unsigned char* in, unsigned char* out, size_t n) {
  while (n--) {
    unsigned char t;

    k->i++;
    t = k->s[k->i];
    k->j = (unsigned char)(k->j + t);
    k->s[k->i] = k->s[k->j];
    k->s[k->j] = t;
    *out++ = *in++ ^ k->s[(unsigned char)(k->s[k->i] + t)];
  }
}

/* ---- the cryptor ---- */
typedef void (*block_fn)(const void* key, const unsigned char* in, unsigned char* out);

struct _CCCryptor {
  int op, alg, mode, pad;
  size_t bs; /* block size */
  block_fn enc, dec;
  union {
    aes_key aes;
    des_key des[3];
    rc4_key rc4;
  } key;
  rc4_key rc4_initial;
  unsigned char iv0[16], iv[16];
  struct gcm_state* gcm; /* the streaming GCM functions */
  unsigned char buf[16]; /* ECB and CBC: input that does not fill a block yet */
  size_t nbuf;
  unsigned char ks[16]; /* CTR, OFB and CFB: the current key stream block and the bytes used */
  size_t ksused;
};

struct gcm_state;
static int gcm_new(struct _CCCryptor* c, const void* key, size_t keylen);
static void gcm_free(struct _CCCryptor* c);

static size_t round_down(size_t n, size_t bs) {
  return n - n % bs;
}

static int is_block_mode(const struct _CCCryptor* c) {
  return c->mode == MODE_ECB || c->mode == MODE_CBC;
}

static void cryptor_reset_state(struct _CCCryptor* c, const void* iv) {
  memset(c->iv0, 0, sizeof c->iv0);
  if (iv && c->mode != MODE_ECB && c->mode != MODE_RC4)
    memcpy(c->iv0, iv, c->bs);
  memcpy(c->iv, c->iv0, sizeof c->iv);
  c->nbuf = 0;
  c->ksused = c->bs; /* the first byte needs a new key stream block */
  if (c->alg == ALG_RC4)
    c->key.rc4 = c->rc4_initial;
}

static int cryptor_new(struct _CCCryptor** out, int op, int mode, int alg, int pad, const void* iv, const void* key,
                       size_t keylen) {
  struct _CCCryptor* c;

  if (!out || !key || (op != kCCEncrypt && op != kCCDecrypt))
    return kCCParamError;

  if (alg == ALG_CAST || alg == ALG_RC2 || alg == ALG_BLOWFISH)
    return kCCUnimplemented;
  if (alg > ALG_BLOWFISH)
    return kCCParamError;

  if (alg == ALG_RC4) {
    if (mode != MODE_RC4 || keylen < 1 || keylen > 512)
      return mode != MODE_RC4 ? kCCParamError : kCCKeySizeError;
  } else if (mode == MODE_GCM) {
    if (alg != ALG_AES)
      return kCCParamError;
  } else if (mode != MODE_ECB && mode != MODE_CBC && mode != MODE_CFB && mode != MODE_CTR && mode != MODE_OFB &&
             mode != MODE_CFB8) {
    return kCCParamError;
  }

  if (alg == ALG_AES && keylen != 16 && keylen != 24 && keylen != 32)
    return kCCKeySizeError;
  if (alg == ALG_DES && keylen != 8)
    return kCCKeySizeError;
  if (alg == ALG_3DES && keylen != 24)
    return kCCKeySizeError;

  c = calloc(1, sizeof *c);

  if (!c)
    return kCCMemoryFailure;

  c->op = op;
  c->alg = alg;
  c->mode = mode;
  c->pad = pad == 1 && (mode == MODE_ECB || mode == MODE_CBC);
  c->bs = alg == ALG_AES ? 16 : 8;

  if (alg == ALG_AES) {
    aes_expand(&c->key.aes, key, keylen);
    c->enc = aes_encrypt_block;
    c->dec = aes_decrypt_block;
  } else if (alg == ALG_DES) {
    des_expand(&c->key.des[0], key);
    c->enc = des_encrypt_block;
    c->dec = des_decrypt_block;
  } else if (alg == ALG_3DES) {
    for (int i = 0; i < 3; i++)
      des_expand(&c->key.des[i], (const unsigned char*)key + 8 * i);
    c->enc = tdes_encrypt_block;
    c->dec = tdes_decrypt_block;
  } else {
    rc4_expand(&c->key.rc4, key, keylen);
    c->rc4_initial = c->key.rc4;
  }

  if (mode == MODE_GCM) {
    int st = gcm_new(c, key, keylen);

    if (st != kCCSuccess) {
      free(c);
      return st;
    }
  }

  cryptor_reset_state(c, iv);
  *out = c;
  return kCCSuccess;
}

int CCCryptorCreateWithMode(uint32_t op, uint32_t mode, uint32_t alg, uint32_t padding, const void* iv,
                            const void* key, size_t keyLength, const void* tweak, size_t tweakLength, int numRounds,
                            uint32_t options, struct _CCCryptor** cryptorRef) {
  (void)tweak;
  (void)tweakLength;
  (void)numRounds;
  (void)options;
  return cryptor_new(cryptorRef, (int)op, (int)mode, (int)alg, (int)padding, iv, key, keyLength);
}

static int mode_from_options(uint32_t alg, uint32_t options) {
  if (alg == ALG_RC4)
    return MODE_RC4;
  return options & kCCOptionECBMode ? MODE_ECB : MODE_CBC;
}

int CCCryptorCreate(uint32_t op, uint32_t alg, uint32_t options, const void* key, size_t keyLength, const void* iv,
                    struct _CCCryptor** cryptorRef) {
  return cryptor_new(cryptorRef, (int)op, mode_from_options(alg, options), (int)alg, (int)(options & kCCOptionPKCS7Padding),
                     iv, key, keyLength);
}

/* The caller's memory is not used: the cryptor is allocated, and CCCryptorRelease frees it. */
int CCCryptorCreateFromData(uint32_t op, uint32_t alg, uint32_t options, const void* key, size_t keyLength,
                            const void* iv, const void* data, size_t dataLength, struct _CCCryptor** cryptorRef,
                            size_t* dataUsed) {
  (void)data;
  (void)dataLength;

  int st = CCCryptorCreate(op, alg, options, key, keyLength, iv, cryptorRef);

  if (st == kCCSuccess && dataUsed)
    *dataUsed = 16;
  return st;
}

int CCCryptorRelease(struct _CCCryptor* c) {
  if (c) {
    gcm_free(c);
    memset(c, 0, sizeof *c);
    free(c);
  }

  return kCCSuccess;
}

/* What an update with LEN more bytes writes. */
static size_t update_size(const struct _CCCryptor* c, size_t len) {
  if (!is_block_mode(c))
    return len;

  size_t total = c->nbuf + len;

  if (c->op == kCCDecrypt && c->pad)
    return total ? round_down(total - 1, c->bs) : 0; /* the last block waits for the padding */
  return round_down(total, c->bs);
}

size_t CCCryptorGetOutputLength(struct _CCCryptor* c, size_t inputLength, _Bool final) {
  if (!c)
    return 0;

  if (!final)
    return update_size(c, inputLength);

  if (!is_block_mode(c))
    return inputLength;

  size_t total = c->nbuf + inputLength;

  if (c->op == kCCEncrypt && c->pad)
    return round_down(total, c->bs) + c->bs;
  if (c->op == kCCDecrypt && c->pad)
    return total; /* the padding is not known yet */
  return round_down(total, c->bs);
}

static void xor_bytes(unsigned char* d, const unsigned char* a, const unsigned char* b, size_t n) {
  for (size_t i = 0; i < n; i++)
    d[i] = a[i] ^ b[i];
}

/* One block of ECB or CBC. */
static void block_step(struct _CCCryptor* c, const unsigned char* in, unsigned char* out) {
  unsigned char t[16];

  if (c->op == kCCEncrypt) {
    if (c->mode == MODE_CBC) {
      xor_bytes(t, in, c->iv, c->bs);
      c->enc(&c->key, t, out);
      memcpy(c->iv, out, c->bs);
    } else {
      c->enc(&c->key, in, out);
    }
  } else {
    unsigned char save[16];

    memcpy(save, in, c->bs); /* IN and OUT may be the same buffer */
    c->dec(&c->key, in, t);

    if (c->mode == MODE_CBC) {
      xor_bytes(out, t, c->iv, c->bs);
      memcpy(c->iv, save, c->bs);
    } else {
      memcpy(out, t, c->bs);
    }
  }
}

/* Only the low 64 bits of the counter block count: the carry out of them is lost, as on macOS. */
static void ctr_increment(unsigned char* ctr, size_t n) {
  for (size_t i = n; i-- > n - 8;)
    if (++ctr[i])
      break;
}

static void stream_process(struct _CCCryptor* c, const unsigned char* in, unsigned char* out, size_t n) {
  if (c->mode == MODE_RC4) {
    rc4_crypt(&c->key.rc4, in, out, n);
    return;
  }

  if (c->mode == MODE_CFB8) {
    for (size_t i = 0; i < n; i++) {
      unsigned char k[16], ct;

      c->enc(&c->key, c->iv, k);
      ct = c->op == kCCEncrypt ? (unsigned char)(in[i] ^ k[0]) : in[i];
      out[i] = (unsigned char)(in[i] ^ k[0]);
      memmove(c->iv, c->iv + 1, c->bs - 1);
      c->iv[c->bs - 1] = ct;
    }

    return;
  }

  for (size_t i = 0; i < n; i++) {
    unsigned char b = in[i];

    if (c->ksused == c->bs) {
      if (c->mode == MODE_CTR) {
        c->enc(&c->key, c->iv, c->ks);
        ctr_increment(c->iv, c->bs);
      } else {
        c->enc(&c->key, c->iv, c->ks); /* OFB: the key stream is the next input, CFB: the ciphertext replaces it below */
        if (c->mode == MODE_OFB)
          memcpy(c->iv, c->ks, c->bs);
      }

      c->ksused = 0;
    }

    out[i] = (unsigned char)(b ^ c->ks[c->ksused]);

    if (c->mode == MODE_CFB)
      c->iv[c->ksused] = c->op == kCCEncrypt ? out[i] : b;
    c->ksused++;
  }
}

int CCCryptorUpdate(struct _CCCryptor* c, const void* dataIn, size_t dataInLength, void* dataOut,
                    size_t dataOutAvailable, size_t* dataOutMoved) {
  if (!c || (!dataIn && dataInLength) || !dataOutMoved)
    return kCCParamError;

  size_t need = update_size(c, dataInLength);

  if (dataOutAvailable < need) {
    *dataOutMoved = need;
    return kCCBufferTooSmall;
  }

  const unsigned char* in = dataIn;
  unsigned char* out = dataOut;

  if (!is_block_mode(c)) {
    stream_process(c, in, out, dataInLength);
    *dataOutMoved = dataInLength;
    return kCCSuccess;
  }

  size_t done = 0;

  /* The input may be the output buffer (in place): finish with the input of a block before it is overwritten. */
  while (done < need) {
    unsigned char block[16];

    if (c->nbuf) {
      size_t take = c->bs - c->nbuf;

      memcpy(block, c->buf, c->nbuf);
      memcpy(block + c->nbuf, in, take);
      in += take;
      dataInLength -= take;
      c->nbuf = 0;
    } else {
      memcpy(block, in, c->bs);
      in += c->bs;
      dataInLength -= c->bs;
    }

    block_step(c, block, out + done);
    done += c->bs;
  }

  memcpy(c->buf + c->nbuf, in, dataInLength);
  c->nbuf += dataInLength;
  *dataOutMoved = done;
  return kCCSuccess;
}

int CCCryptorFinal(struct _CCCryptor* c, void* dataOut, size_t dataOutAvailable, size_t* dataOutMoved) {
  if (!c || !dataOutMoved)
    return kCCParamError;

  *dataOutMoved = 0;

  if (!is_block_mode(c))
    return kCCSuccess;

  unsigned char* out = dataOut;

  if (c->op == kCCEncrypt) {
    if (!c->pad)
      return c->nbuf ? kCCAlignmentError : kCCSuccess;

    if (dataOutAvailable < c->bs)
      return kCCBufferTooSmall;

    unsigned char block[16];
    size_t padlen = c->bs - c->nbuf;

    memcpy(block, c->buf, c->nbuf);
    memset(block + c->nbuf, (int)padlen, padlen);
    block_step(c, block, out);
    c->nbuf = 0;
    *dataOutMoved = c->bs;
    return kCCSuccess;
  }

  if (!c->pad)
    return c->nbuf ? kCCAlignmentError : kCCSuccess;

  if (c->nbuf == 0)
    return kCCSuccess;
  if (c->nbuf != c->bs)
    return kCCAlignmentError;
  if (dataOutAvailable < c->nbuf)
    return kCCBufferTooSmall;

  unsigned char block[16];

  block_step(c, c->buf, block);
  c->nbuf = 0;

  /* A last byte that is no padding length leaves the block whole. */
  size_t padlen = block[c->bs - 1];
  size_t n = padlen >= 1 && padlen <= c->bs ? c->bs - padlen : c->bs;

  memcpy(out, block, n);
  *dataOutMoved = n;
  return kCCSuccess;
}

/* ECB, and the modes that need no state, return an error from CCCryptorReset on macOS. */
int CCCryptorReset(struct _CCCryptor* c, const void* iv) {
  if (!c)
    return kCCParamError;
  if (c->mode != MODE_CBC && c->mode != MODE_CTR)
    return kCCUnimplemented;

  cryptor_reset_state(c, iv);
  return kCCSuccess;
}

int CCCrypt(uint32_t op, uint32_t alg, uint32_t options, const void* key, size_t keyLength, const void* iv,
            const void* dataIn, size_t dataInLength, void* dataOut, size_t dataOutAvailable, size_t* dataOutMoved) {
  struct _CCCryptor* c;
  int st = CCCryptorCreate(op, alg, options, key, keyLength, iv, &c);

  if (st != kCCSuccess)
    return st;

  size_t need = CCCryptorGetOutputLength(c, dataInLength, 1), moved = 0, last = 0;

  if (dataOutAvailable < need) {
    if (dataOutMoved)
      *dataOutMoved = need;
    CCCryptorRelease(c);
    return kCCBufferTooSmall;
  }

  st = CCCryptorUpdate(c, dataIn, dataInLength, dataOut, dataOutAvailable, &moved);

  if (st == kCCSuccess) {
    st = CCCryptorFinal(c, (unsigned char*)dataOut + moved, dataOutAvailable - moved, &last);

    if (st == kCCSuccess)
      moved += last;
  }

  if (dataOutMoved)
    *dataOutMoved = moved;
  CCCryptorRelease(c);
  return st;
}

/* ---- AES-GCM (the one-shot functions of CommonCryptorSPI.h) ---- */
static void gcm_mult(unsigned char* x, const unsigned char* h) {
  unsigned char z[16] = {0}, v[16];

  memcpy(v, h, 16);

  for (int i = 0; i < 128; i++) {
    if (x[i >> 3] & (0x80 >> (i & 7)))
      for (int j = 0; j < 16; j++)
        z[j] ^= v[j];

    int lsb = v[15] & 1;

    for (int j = 15; j > 0; j--)
      v[j] = (unsigned char)((v[j] >> 1) | (v[j - 1] << 7));
    v[0] >>= 1;

    if (lsb)
      v[0] ^= 0xe1;
  }

  memcpy(x, z, 16);
}

static void ghash_update(unsigned char* y, const unsigned char* h, const unsigned char* data, size_t n) {
  while (n) {
    size_t take = n < 16 ? n : 16;

    for (size_t i = 0; i < take; i++)
      y[i] ^= data[i];
    gcm_mult(y, h);
    data += take;
    n -= take;
  }
}

static void put_be64(unsigned char* p, uint64_t v) {
  for (int i = 7; i >= 0; i--, v >>= 8)
    p[i] = (unsigned char)v;
}

static int gcm_run(int encrypt, uint32_t alg, const void* key, size_t keyLength, const void* iv, size_t ivLength,
                   const void* aData, size_t aDataLength, const void* in, size_t len, void* out, unsigned char* tag,
                   size_t tagLength, unsigned char* tagOut) {
  aes_key k;
  unsigned char h[16] = {0}, j0[16], ctr[16], ks[16], y[16] = {0}, lens[16], full[16];
  const unsigned char* src = in;
  unsigned char* dst = out;

  if (alg != ALG_AES || !key || (!iv && ivLength) || ivLength < 12 || tagLength > 16 || tagLength == 0 || (len && (!in || !out)))
    return kCCParamError;
  if (keyLength != 16 && keyLength != 24 && keyLength != 32)
    return kCCKeySizeError;

  aes_expand(&k, key, keyLength);
  aes_encrypt_block(&k, h, h);

  if (ivLength == 12) {
    memcpy(j0, iv, 12);
    j0[12] = j0[13] = j0[14] = 0;
    j0[15] = 1;
  } else {
    unsigned char l[16] = {0};
    unsigned char yy[16] = {0};

    ghash_update(yy, h, iv, ivLength);
    put_be64(l + 8, (uint64_t)ivLength * 8);
    ghash_update(yy, h, l, 16);
    memcpy(j0, yy, 16);
  }

  ghash_update(y, h, aData, aDataLength);
  memcpy(ctr, j0, 16);

  for (size_t off = 0; off < len; off += 16) {
    size_t n = len - off < 16 ? len - off : 16;
    unsigned char block[16] = {0};

    for (int i = 15; i >= 12; i--)
      if (++ctr[i])
        break;
    aes_encrypt_block(&k, ctr, ks);

    if (!encrypt)
      memcpy(block, src + off, n);
    for (size_t i = 0; i < n; i++)
      dst[off + i] = (unsigned char)(src[off + i] ^ ks[i]);
    if (encrypt)
      memcpy(block, dst + off, n);
    ghash_update(y, h, block, n < 16 ? 16 : n); /* the last block is padded with zeros */
  }

  put_be64(lens, (uint64_t)aDataLength * 8);
  put_be64(lens + 8, (uint64_t)len * 8);
  ghash_update(y, h, lens, 16);
  aes_encrypt_block(&k, j0, full);

  for (int i = 0; i < 16; i++)
    full[i] ^= y[i];

  if (encrypt) {
    memcpy(tagOut, full, tagLength);
    return kCCSuccess;
  }

  return memcmp(full, tag, tagLength) == 0 ? kCCSuccess : kCCUnspecifiedError; /* with the plaintext written */
}

int CCCryptorGCMOneshotEncrypt(uint32_t alg, const void* key, size_t keyLength, const void* iv, size_t ivLength,
                               const void* aData, size_t aDataLength, const void* dataIn, size_t dataInLength,
                               void* dataOut, void* tagOut, size_t tagLength) {
  return gcm_run(1, alg, key, keyLength, iv, ivLength, aData, aDataLength, dataIn, dataInLength, dataOut, NULL,
                 tagLength, tagOut);
}

int CCCryptorGCMOneshotDecrypt(uint32_t alg, const void* key, size_t keyLength, const void* iv, size_t ivLength,
                               const void* aData, size_t aDataLength, const void* dataIn, size_t dataInLength,
                               void* dataOut, const void* tagIn, size_t tagLength) {
  return gcm_run(0, alg, key, keyLength, iv, ivLength, aData, aDataLength, dataIn, dataInLength, dataOut,
                 (unsigned char*)(uintptr_t)tagIn, tagLength, NULL);
}

/* ---- streaming GCM: CCCryptorCreateWithMode with kCCModeGCM, then CCCryptorGCMAddIV, AddAAD, Encrypt or Decrypt, Final ---- */
struct gcm_state {
  aes_key k;
  unsigned char h[16], y[16], j0[16], ctr[16], ks[16], gbuf[16];
  size_t ksused, ngbuf;
  uint64_t aad_len, data_len;
  int stage; /* 0: wants the IV, 1: AAD, 2: data */
};

static int gcm_new(struct _CCCryptor* c, const void* key, size_t keylen) {
  struct gcm_state* g;

  if (keylen != 16 && keylen != 24 && keylen != 32)
    return kCCKeySizeError;

  g = calloc(1, sizeof *g);

  if (!g)
    return kCCMemoryFailure;

  aes_expand(&g->k, key, keylen);
  aes_encrypt_block(&g->k, g->h, g->h);
  g->ksused = 16;
  c->gcm = g;
  return kCCSuccess;
}

static void gcm_free(struct _CCCryptor* c) {
  if (c->gcm) {
    memset(c->gcm, 0, sizeof *c->gcm);
    free(c->gcm);
    c->gcm = NULL;
  }
}

/* Hashes the bytes in blocks, keeping the incomplete last block. */
static void gcm_hash(struct gcm_state* g, const unsigned char* p, size_t n) {
  while (n) {
    size_t take = 16 - g->ngbuf < n ? 16 - g->ngbuf : n;

    memcpy(g->gbuf + g->ngbuf, p, take);
    g->ngbuf += take;
    p += take;
    n -= take;

    if (g->ngbuf == 16) {
      ghash_update(g->y, g->h, g->gbuf, 16);
      g->ngbuf = 0;
    }
  }
}

static void gcm_flush(struct gcm_state* g) {
  if (g->ngbuf) {
    memset(g->gbuf + g->ngbuf, 0, 16 - g->ngbuf);
    ghash_update(g->y, g->h, g->gbuf, 16);
    g->ngbuf = 0;
  }
}

int CCCryptorGCMAddIV(struct _CCCryptor* c, const void* iv, size_t ivLen) {
  struct gcm_state* g;

  if (!c || !c->gcm || (!iv && ivLen) || ivLen == 0)
    return kCCParamError;

  g = c->gcm;
  memset(g->y, 0, 16);
  g->ngbuf = 0;
  g->aad_len = g->data_len = 0;
  g->ksused = 16;

  if (ivLen == 12) {
    memcpy(g->j0, iv, 12);
    g->j0[12] = g->j0[13] = g->j0[14] = 0;
    g->j0[15] = 1;
  } else {
    unsigned char l[16] = {0}, yy[16] = {0};

    ghash_update(yy, g->h, iv, ivLen);
    put_be64(l + 8, (uint64_t)ivLen * 8);
    ghash_update(yy, g->h, l, 16);
    memcpy(g->j0, yy, 16);
  }

  memcpy(g->ctr, g->j0, 16);
  g->stage = 1;
  return kCCSuccess;
}

int CCCryptorGCMAddAAD(struct _CCCryptor* c, const void* aad, size_t aadLen) {
  if (!c || !c->gcm || (!aad && aadLen))
    return kCCParamError;
  if (c->gcm->stage != 1)
    return kCCUnspecifiedError;

  gcm_hash(c->gcm, aad, aadLen);
  c->gcm->aad_len += aadLen;
  return kCCSuccess;
}

static int gcm_data(struct _CCCryptor* c, int encrypt, const void* in, size_t len, void* out) {
  struct gcm_state* g;
  const unsigned char* src = in;
  unsigned char* dst = out;

  if (!c || !c->gcm || (len && (!in || !out)))
    return kCCParamError;

  g = c->gcm;

  if (g->stage == 0)
    return kCCUnspecifiedError;

  if (g->stage == 1) {
    gcm_flush(g);
    g->stage = 2;
  }

  for (size_t i = 0; i < len; i++) {
    unsigned char b = src[i], o;

    if (g->ksused == 16) {
      for (int j = 15; j >= 12; j--)
        if (++g->ctr[j])
          break;
      aes_encrypt_block(&g->k, g->ctr, g->ks);
      g->ksused = 0;
    }

    o = (unsigned char)(b ^ g->ks[g->ksused++]);
    dst[i] = o;
    gcm_hash(g, encrypt ? &o : &b, 1);
  }

  g->data_len += len;
  return kCCSuccess;
}

int CCCryptorGCMEncrypt(struct _CCCryptor* c, const void* in, size_t len, void* out) {
  return gcm_data(c, 1, in, len, out);
}

int CCCryptorGCMDecrypt(struct _CCCryptor* c, const void* in, size_t len, void* out) {
  return gcm_data(c, 0, in, len, out);
}

int CCCryptorGCMFinal(struct _CCCryptor* c, void* tag, size_t* tagLength) {
  struct gcm_state* g;
  unsigned char lens[16], full[16];
  size_t n;

  if (!c || !c->gcm || !tag || !tagLength)
    return kCCParamError;

  g = c->gcm;

  if (g->stage == 0)
    return kCCUnspecifiedError;

  gcm_flush(g);
  put_be64(lens, g->aad_len * 8);
  put_be64(lens + 8, g->data_len * 8);
  ghash_update(g->y, g->h, lens, 16);
  aes_encrypt_block(&g->k, g->j0, full);

  for (int i = 0; i < 16; i++)
    full[i] ^= g->y[i];

  n = *tagLength < 16 ? *tagLength : 16;
  memcpy(tag, full, n);
  *tagLength = n;
  return kCCSuccess;
}

int CCCryptorGCMReset(struct _CCCryptor* c) {
  if (!c || !c->gcm)
    return kCCParamError;

  c->gcm->stage = 0;
  c->gcm->ksused = 16;
  return kCCSuccess;
}
