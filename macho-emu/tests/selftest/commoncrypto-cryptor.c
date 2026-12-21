/* CommonCrypto CCCryptor: AES, DES, 3DES and RC4 in all modes, the sizes of the pieces that update and final write,
   and the error codes. The expected output is what macOS 26 prints. */
#include <CommonCrypto/CommonCryptor.h>
#include <stdio.h>
#include <string.h>

static void hex(const unsigned char* p, size_t n) {
  for (size_t i = 0; i < n; i++)
    printf("%02x", p[i]);
  printf("\n");
}

static unsigned char key[32], iv[16], data[128];

static const char* const mode_names[] = {"", "ecb", "cbc", "cfb", "ctr", "", "", "ofb", "", "rc4", "cfb8"};
static const char* const alg_names[] = {"aes", "des", "3des", "cast", "rc4"};

/* Encrypts N bytes in pieces of CHUNK bytes and decrypts the result again. */
static void roundtrip(int alg, int mode, int pad, size_t keylen, size_t n, size_t chunk) {
  CCCryptorRef c;
  unsigned char ct[256], pt[256];
  size_t total = 0, moved;
  int st;

  st = CCCryptorCreateWithMode(kCCEncrypt, mode, alg, pad, iv, key, keylen, NULL, 0, 0, kCCModeOptionCTR_BE, &c);

  if (st) {
    printf("%s %s pad %d key %zu: create %d\n", alg_names[alg], mode_names[mode], pad, keylen, st);
    return;
  }

  printf("%s %s pad %d key %zu n %zu chunk %zu:", alg_names[alg], mode_names[mode], pad, keylen, n, chunk);

  for (size_t off = 0; off < n || (off == 0 && n == 0); off += chunk) {
    size_t m = n - off < chunk ? n - off : chunk;

    st = CCCryptorUpdate(c, data + off, m, ct + total, sizeof ct - total, &moved);
    printf(" u%d/%zu", st, moved);
    if (st == 0)
      total += moved;
    if (n == 0)
      break;
  }

  st = CCCryptorFinal(c, ct + total, sizeof ct - total, &moved);
  printf(" f%d/%zu\n", st, moved);
  if (st == 0)
    total += moved;
  CCCryptorRelease(c);
  printf("  ct ");
  hex(ct, total);

  if (CCCryptorCreateWithMode(kCCDecrypt, mode, alg, pad, iv, key, keylen, NULL, 0, 0, kCCModeOptionCTR_BE, &c))
    return;

  size_t dtotal = 0;

  for (size_t off = 0; off < total; off += chunk + 1) {
    size_t m = total - off < chunk + 1 ? total - off : chunk + 1;

    st = CCCryptorUpdate(c, ct + off, m, pt + dtotal, sizeof pt - dtotal, &moved);
    if (st == 0)
      dtotal += moved;
  }

  st = CCCryptorFinal(c, pt + dtotal, sizeof pt - dtotal, &moved);
  if (st == 0)
    dtotal += moved;
  CCCryptorRelease(c);
  printf("  decrypt %d: %s\n", st, dtotal == n && memcmp(pt, data, n) == 0 ? "same" : "DIFFERENT");
}

int main(void) {
  for (int i = 0; i < 32; i++)
    key[i] = (unsigned char)(i * 5 + 1);
  for (int i = 0; i < 16; i++)
    iv[i] = (unsigned char)(0xf0 + i);
  for (int i = 0; i < 128; i++)
    data[i] = (unsigned char)(i * 3 + 7);

  static const size_t lens[] = {0, 1, 7, 8, 15, 16, 17, 31, 32, 33, 50};
  static const int modes[] = {kCCModeECB, kCCModeCBC, kCCModeCFB, kCCModeCTR, kCCModeOFB, kCCModeCFB8};

  for (int alg = 0; alg <= 2; alg++) {
    size_t klen = alg == 0 ? 16 : alg == 1 ? 8 : 24;

    for (size_t m = 0; m < 6; m++)
      for (int pad = 0; pad < 2; pad++) {
        if (pad && modes[m] > kCCModeCBC)
          continue;

        for (size_t l = 0; l < sizeof lens / sizeof lens[0]; l++) {
          size_t bs = alg == 0 ? 16 : 8, n = lens[l];

          if (!pad && modes[m] <= kCCModeCBC)
            n -= n % bs; /* only whole blocks without padding */
          roundtrip(alg, modes[m], pad, klen, n, 5);
        }
      }
  }

  for (size_t kl = 16; kl <= 32; kl += 8)
    roundtrip(0, kCCModeCBC, 1, kl, 40, 16);

  /* RC4 */
  {
    CCCryptorRef c;
    unsigned char out[64];
    size_t moved;
    int st = CCCryptorCreateWithMode(kCCEncrypt, kCCModeRC4, kCCAlgorithmRC4, 0, NULL, key, 16, NULL, 0, 0, 0, &c);

    st |= CCCryptorUpdate(c, data, 40, out, sizeof out, &moved);
    printf("rc4 %d/%zu ", st, moved);
    hex(out, moved);
    CCCryptorRelease(c);
  }

  /* The counter of CTR mode carries into the whole 128 bits. */
  {
    unsigned char civ[16], out[64];
    CCCryptorRef c;
    size_t moved;

    memset(civ, 0xff, 16);
    civ[0] = 0x12;
    CCCryptorCreateWithMode(kCCEncrypt, kCCModeCTR, kCCAlgorithmAES, 0, civ, key, 16, NULL, 0, 0,
                            kCCModeOptionCTR_BE, &c);
    CCCryptorUpdate(c, data, 48, out, sizeof out, &moved);
    printf("ctr carry %zu ", moved);
    hex(out, moved);
    CCCryptorRelease(c);
  }

  /* Output sizes of CCCryptorGetOutputLength. */
  static const size_t sizes[] = {0, 1, 15, 16, 17, 31, 32, 33};

  for (int op = 0; op < 2; op++)
    for (int pad = 0; pad < 2; pad++)
      for (int mode = kCCModeECB; mode <= kCCModeCFB; mode++) {
        CCCryptorRef c;

        if (mode == kCCModeECB + 2 && pad)
          continue;
        CCCryptorCreateWithMode(op, mode, kCCAlgorithmAES, pad, iv, key, 16, NULL, 0, 0, 0, &c);
        printf("outlen op %d pad %d mode %d:", op, pad, mode);

        for (size_t i = 0; i < sizeof sizes / sizeof sizes[0]; i++)
          printf(" %zu/%zu", CCCryptorGetOutputLength(c, sizes[i], false), CCCryptorGetOutputLength(c, sizes[i], true));

        printf("\n");
        CCCryptorRelease(c);
      }

  /* CCCrypt: results and errors */
  {
    unsigned char out[64], plain[64];
    size_t moved = 777;
    int st;

    st = CCCrypt(kCCEncrypt, kCCAlgorithmAES, kCCOptionPKCS7Padding, key, 16, iv, data, 20, out, sizeof out, &moved);
    printf("CCCrypt cbc pad: %d %zu ", st, moved);
    hex(out, moved);
    st = CCCrypt(kCCDecrypt, kCCAlgorithmAES, kCCOptionPKCS7Padding, key, 16, iv, out, moved, plain, sizeof plain,
                 &moved);
    printf("CCCrypt decrypt: %d %zu %s\n", st, moved, memcmp(plain, data, 20) == 0 ? "same" : "DIFFERENT");
    st = CCCrypt(kCCEncrypt, kCCAlgorithmAES, kCCOptionPKCS7Padding | kCCOptionECBMode, key, 32, NULL, data, 20, out,
                 sizeof out, &moved);
    printf("CCCrypt ecb pad: %d %zu ", st, moved);
    hex(out, moved);
    st = CCCrypt(kCCEncrypt, kCCAlgorithmAES, 0, key, 16, NULL, data, 32, out, sizeof out, &moved);
    printf("CCCrypt cbc zero iv: %d %zu ", st, moved);
    hex(out, moved);
    st = CCCrypt(kCCEncrypt, kCCAlgorithmAES, kCCOptionPKCS7Padding, key, 16, iv, data, 20, out, 16, &moved);
    printf("buffer too small: %d %zu\n", st, moved);
    st = CCCrypt(kCCEncrypt, kCCAlgorithmAES, kCCOptionPKCS7Padding, key, 16, iv, data, 20, out, 32, &moved);
    printf("buffer exact: %d %zu\n", st, moved);
    moved = 5;
    st = CCCrypt(kCCDecrypt, kCCAlgorithmAES, kCCOptionPKCS7Padding, key, 16, iv, data, 32, out, 16, &moved);
    printf("decrypt buffer too small: %d %zu\n", st, moved);
    st = CCCrypt(kCCEncrypt, kCCAlgorithmAES, 0, key, 16, iv, data, 20, out, sizeof out, &moved);
    printf("unaligned without padding: %d %zu\n", st, moved);
    moved = 5;
    st = CCCrypt(kCCEncrypt, kCCAlgorithmAES, 0, key, 15, iv, data, 16, out, sizeof out, &moved);
    printf("key of 15 bytes: %d %zu\n", st, moved);
    st = CCCrypt(kCCEncrypt, kCCAlgorithmDES, 0, key, 7, iv, data, 16, out, sizeof out, &moved);
    printf("des key of 7 bytes: %d\n", st);
    st = CCCrypt(kCCEncrypt, kCCAlgorithm3DES, 0, key, 16, iv, data, 16, out, sizeof out, &moved);
    printf("3des key of 16 bytes: %d\n", st);
    st = CCCrypt(kCCEncrypt, kCCAlgorithmAES, 0, key, 16, iv, NULL, 0, out, sizeof out, &moved);
    printf("no data: %d %zu\n", st, moved);

    /* A wrong key leaves the block whole unless its last byte looks like a padding length. */
    int whole = 0, stripped = 0, errors = 0;

    for (int k = 0; k < 64; k++) {
      unsigned char k2[16];

      memcpy(k2, key, 16);
      k2[0] = (unsigned char)k;
      st = CCCrypt(kCCDecrypt, kCCAlgorithmAES, kCCOptionPKCS7Padding, k2, 16, iv, data, 32, plain, sizeof plain,
                   &moved);
      if (st)
        errors++;
      else if (moved == 32)
        whole++;
      else
        stripped++;
    }

    printf("wrong keys: %d whole, %d stripped, %d errors\n", whole, stripped, errors);
  }

  /* Update and final with a small buffer, reset, release */
  {
    CCCryptorRef c;
    unsigned char out[64];
    size_t moved = 0;
    int st = CCCryptorCreate(kCCEncrypt, kCCAlgorithmAES, kCCOptionPKCS7Padding, key, 16, iv, &c);

    printf("create %d\n", st);
    st = CCCryptorUpdate(c, data, 40, out, 16, &moved);
    printf("update small: %d %zu\n", st, moved);
    st = CCCryptorUpdate(c, data, 40, out, 32, &moved);
    printf("update: %d %zu\n", st, moved);
    st = CCCryptorFinal(c, out + 32, 4, &moved);
    printf("final small: %d %zu\n", st, moved);
    st = CCCryptorFinal(c, out + 32, 16, &moved);
    printf("final: %d %zu\n", st, moved);
    st = CCCryptorReset(c, iv);
    printf("reset: %d\n", st);
    st = CCCryptorUpdate(c, data, 40, out, 32, &moved);
    printf("update after reset: %d %zu ", st, moved);
    hex(out, moved);
    printf("release: %d, null: %d\n", CCCryptorRelease(c), CCCryptorRelease(NULL));

    CCCryptorCreate(kCCEncrypt, kCCAlgorithmAES, kCCOptionECBMode, key, 16, NULL, &c);
    printf("reset ecb: %d\n", CCCryptorReset(c, NULL));
    CCCryptorRelease(c);
    CCCryptorCreateWithMode(kCCEncrypt, kCCModeCTR, kCCAlgorithmAES, 0, iv, key, 16, NULL, 0, 0, kCCModeOptionCTR_BE, &c);
    CCCryptorUpdate(c, data, 5, out, sizeof out, &moved);
    printf("reset ctr: %d ", CCCryptorReset(c, iv));
    CCCryptorUpdate(c, data, 20, out, sizeof out, &moved);
    hex(out, moved);
    CCCryptorRelease(c);
    printf("create cfb: %d\n",
           CCCryptorCreateWithMode(kCCEncrypt, kCCModeCFB, kCCAlgorithmAES, 0, iv, key, 16, NULL, 0, 0, 0, &c));
    CCCryptorRelease(c);
  }

  return 0;
}
