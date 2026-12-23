/* CommonCrypto digests, HMAC, PBKDF2 and random bytes. The expected output is what macOS 26 prints. */
#include <CommonCrypto/CommonCrypto.h>
#include <CommonCrypto/CommonRandom.h>
#include <stdio.h>
#include <string.h>

static void hex(const unsigned char* p, size_t n) {
  for (size_t i = 0; i < n; i++)
    printf("%02x", p[i]);
  printf("\n");
}

static void fill(unsigned char* p, size_t n, unsigned seed) {
  for (size_t i = 0; i < n; i++)
    p[i] = (unsigned char)(i * 7 + 3 + seed * 31);
}

static unsigned char data[1200];

int main(void) {
  static const size_t lens[] = {0, 1, 3, 55, 56, 57, 63, 64, 65, 111, 112, 119, 120, 127, 128, 129, 255, 1000};
  unsigned char md[64];

  fill(data, sizeof data, 1);

  for (size_t i = 0; i < sizeof lens / sizeof lens[0]; i++) {
    size_t n = lens[i];

    printf("len %zu\n", n);
    CC_MD4(data, (CC_LONG)n, md);
    printf("md4 ");
    hex(md, CC_MD4_DIGEST_LENGTH);
    CC_MD5(data, (CC_LONG)n, md);
    printf("md5 ");
    hex(md, CC_MD5_DIGEST_LENGTH);
    CC_SHA1(data, (CC_LONG)n, md);
    printf("sha1 ");
    hex(md, CC_SHA1_DIGEST_LENGTH);
    CC_SHA224(data, (CC_LONG)n, md);
    printf("sha224 ");
    hex(md, CC_SHA224_DIGEST_LENGTH);
    CC_SHA256(data, (CC_LONG)n, md);
    printf("sha256 ");
    hex(md, CC_SHA256_DIGEST_LENGTH);
    CC_SHA384(data, (CC_LONG)n, md);
    printf("sha384 ");
    hex(md, CC_SHA384_DIGEST_LENGTH);
    CC_SHA512(data, (CC_LONG)n, md);
    printf("sha512 ");
    hex(md, CC_SHA512_DIGEST_LENGTH);
  }

  /* The Init, Update and Final functions with pieces of different sizes give the one-shot result. */
  static const size_t pieces[] = {1, 7, 63, 64, 65, 200};
  int bad = 0;

  for (size_t p = 0; p < sizeof pieces / sizeof pieces[0]; p++) {
    unsigned char a[64], b[64];
    CC_MD5_CTX m5;
    CC_SHA1_CTX s1;
    CC_SHA256_CTX s256, s224;
    CC_SHA512_CTX s512, s384;

    CC_MD5_Init(&m5);
    CC_SHA1_Init(&s1);
    CC_SHA256_Init(&s256);
    CC_SHA224_Init(&s224);
    CC_SHA512_Init(&s512);
    CC_SHA384_Init(&s384);

    for (size_t off = 0; off < 1000; off += pieces[p]) {
      size_t n = 1000 - off < pieces[p] ? 1000 - off : pieces[p];

      CC_MD5_Update(&m5, data + off, (CC_LONG)n);
      CC_SHA1_Update(&s1, data + off, (CC_LONG)n);
      CC_SHA256_Update(&s256, data + off, (CC_LONG)n);
      CC_SHA224_Update(&s224, data + off, (CC_LONG)n);
      CC_SHA512_Update(&s512, data + off, (CC_LONG)n);
      CC_SHA384_Update(&s384, data + off, (CC_LONG)n);
    }

    CC_MD5_Final(a, &m5);
    CC_MD5(data, 1000, b);
    bad += memcmp(a, b, 16) != 0;
    CC_SHA1_Final(a, &s1);
    CC_SHA1(data, 1000, b);
    bad += memcmp(a, b, 20) != 0;
    CC_SHA256_Final(a, &s256);
    CC_SHA256(data, 1000, b);
    bad += memcmp(a, b, 32) != 0;
    CC_SHA224_Final(a, &s224);
    CC_SHA224(data, 1000, b);
    bad += memcmp(a, b, 28) != 0;
    CC_SHA512_Final(a, &s512);
    CC_SHA512(data, 1000, b);
    bad += memcmp(a, b, 64) != 0;
    CC_SHA384_Final(a, &s384);
    CC_SHA384(data, 1000, b);
    bad += memcmp(a, b, 48) != 0;
  }

  printf("pieces: %d differ\n", bad);
  printf("sizes %zu %zu %zu %zu %zu\n", sizeof(CC_MD5_CTX), sizeof(CC_SHA1_CTX), sizeof(CC_SHA256_CTX),
         sizeof(CC_SHA512_CTX), sizeof(CCHmacContext));

  /* HMAC with keys shorter than, equal to and longer than the block size */
  static const CCHmacAlgorithm algs[] = {kCCHmacAlgSHA1,   kCCHmacAlgMD5,    kCCHmacAlgSHA256,
                                         kCCHmacAlgSHA384, kCCHmacAlgSHA512, kCCHmacAlgSHA224};
  static const size_t klens[] = {0, 1, 20, 63, 64, 65, 128, 129, 200};
  unsigned char key[200];

  fill(key, sizeof key, 2);

  for (size_t a = 0; a < 6; a++)
    for (size_t k = 0; k < sizeof klens / sizeof klens[0]; k++) {
      unsigned char mac[64], mac2[64];
      CCHmacContext ctx;
      size_t n = a == 0 ? 20 : a == 1 ? 16 : a == 2 ? 32 : a == 3 ? 48 : a == 4 ? 64 : 28;

      CCHmac(algs[a], key, klens[k], data, 333, mac);
      CCHmacInit(&ctx, algs[a], key, klens[k]);
      CCHmacUpdate(&ctx, data, 100);
      CCHmacUpdate(&ctx, data + 100, 233);
      CCHmacFinal(&ctx, mac2);
      printf("hmac %zu keylen %zu %s ", a, klens[k], memcmp(mac, mac2, n) ? "DIFF" : "same");
      hex(mac, n);
    }

  /* PBKDF2 */
  static const CCPseudoRandomAlgorithm prfs[] = {kCCPRFHmacAlgSHA1, kCCPRFHmacAlgSHA224, kCCPRFHmacAlgSHA256,
                                                 kCCPRFHmacAlgSHA384, kCCPRFHmacAlgSHA512};
  static const size_t dklens[] = {1, 20, 32, 64, 100};

  for (size_t p = 0; p < 5; p++)
    for (size_t d = 0; d < 5; d++) {
      unsigned char dk[100];
      int st = CCKeyDerivationPBKDF(kCCPBKDF2, "password", 8, (const uint8_t*)"salt", 4, prfs[p], 2 + (unsigned)d,
                                    dk, dklens[d]);

      printf("pbkdf2 prf %u len %zu st %d ", prfs[p], dklens[d], st);
      hex(dk, dklens[d]);
    }

  {
    unsigned char dk[16];

    printf("pbkdf2 empty password: %d ", CCKeyDerivationPBKDF(kCCPBKDF2, "", 0, (const uint8_t*)"s", 1,
                                                              kCCPRFHmacAlgSHA256, 1, dk, 16));
    hex(dk, 16);
    printf("pbkdf2 rounds 0: %d\n", CCKeyDerivationPBKDF(kCCPBKDF2, "p", 1, (const uint8_t*)"s", 1,
                                                         kCCPRFHmacAlgSHA256, 0, dk, 16));
    printf("pbkdf2 length 0: %d\n", CCKeyDerivationPBKDF(kCCPBKDF2, "p", 1, (const uint8_t*)"s", 1,
                                                         kCCPRFHmacAlgSHA256, 1, dk, 0));
    printf("pbkdf2 bad algorithm: %d\n", CCKeyDerivationPBKDF(1, "p", 1, (const uint8_t*)"s", 1,
                                                              kCCPRFHmacAlgSHA256, 1, dk, 16));
    printf("pbkdf2 bad prf: %d\n", CCKeyDerivationPBKDF(kCCPBKDF2, "p", 1, (const uint8_t*)"s", 1, 9, 1, dk, 16));
  }

  /* random bytes: two calls differ, a call of 0 bytes succeeds */
  {
    unsigned char r1[32], r2[32];

    printf("random: %d %d %d\n", CCRandomGenerateBytes(r1, sizeof r1), CCRandomGenerateBytes(r2, sizeof r2),
           CCRandomGenerateBytes(r1, 0));
    printf("random differ: %d\n", memcmp(r1, r2, 32) != 0);
  }

  return 0;
}
