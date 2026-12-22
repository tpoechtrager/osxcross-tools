/* The streaming AES-GCM functions (CCCryptorGCMAddIV, CCCryptorGCMAddAAD, CCCryptorGCMEncrypt, CCCryptorGCMDecrypt,
   CCCryptorGCMFinal, CCCryptorGCMReset) of a cryptor made with kCCModeGCM. Apple's SPI header declares them, not the SDK.
   The expected output is what macOS 26 prints. */
#include <CommonCrypto/CommonCryptor.h>
#include <stdio.h>
#include <string.h>

int CCCryptorGCMAddIV(CCCryptorRef c, const void* iv, size_t ivLen);
int CCCryptorGCMAddAAD(CCCryptorRef c, const void* aad, size_t aadLen);
int CCCryptorGCMEncrypt(CCCryptorRef c, const void* in, size_t len, void* out);
int CCCryptorGCMDecrypt(CCCryptorRef c, const void* in, size_t len, void* out);
int CCCryptorGCMFinal(CCCryptorRef c, void* tag, size_t* tagLength);
int CCCryptorGCMReset(CCCryptorRef c);

static void hex(const unsigned char* p, size_t n) {
  for (size_t i = 0; i < n; i++)
    printf("%02x", p[i]);
  printf("\n");
}

int main(void) {
  setvbuf(stdout, NULL, _IONBF, 0);
  unsigned char key[32], iv[16], aad[40], data[100], out[100], back[100], tag[16];
  static const size_t pieces[] = {1, 7, 16, 100};

  for (int i = 0; i < 32; i++)
    key[i] = (unsigned char)(i * 7 + 1);
  for (int i = 0; i < 16; i++)
    iv[i] = (unsigned char)(i + 100);
  for (int i = 0; i < 40; i++)
    aad[i] = (unsigned char)(i * 3);
  for (int i = 0; i < 100; i++)
    data[i] = (unsigned char)(i * 5 + 2);

  for (size_t keylen = 16; keylen <= 32; keylen += 8)
    for (int p = 0; p < 4; p++) {
      CCCryptorRef c;
      size_t taglen = 16, n = pieces[p];
      int st = CCCryptorCreateWithMode(kCCEncrypt, 11, kCCAlgorithmAES, 0, NULL, key, keylen, NULL, 0, 0, 0, &c);

      printf("key %zu piece %zu: create %d", keylen, n, st);
      printf(" iv %d", CCCryptorGCMAddIV(c, iv, 12));
      for (size_t off = 0; off < 40; off += n)
        CCCryptorGCMAddAAD(c, aad + off, 40 - off < n ? 40 - off : n);
      for (size_t off = 0; off < 100; off += n)
        CCCryptorGCMEncrypt(c, data + off, 100 - off < n ? 100 - off : n, out + off);
      st = CCCryptorGCMFinal(c, tag, &taglen);
      printf(" final %d length %zu\n", st, taglen);
      hex(out, 100);
      hex(tag, 16);
      CCCryptorRelease(c);

      CCCryptorCreateWithMode(kCCDecrypt, 11, kCCAlgorithmAES, 0, NULL, key, keylen, NULL, 0, 0, 0, &c);
      CCCryptorGCMAddIV(c, iv, 12);
      CCCryptorGCMAddAAD(c, aad, 40);
      CCCryptorGCMDecrypt(c, out, 100, back);
      unsigned char tag2[16];

      taglen = 16;
      CCCryptorGCMFinal(c, tag2, &taglen);
      printf("  decrypt %s, tag %s\n", memcmp(back, data, 100) == 0 ? "same" : "DIFFERENT", memcmp(tag, tag2, 16) == 0 ? "same" : "DIFFERENT");
      CCCryptorRelease(c);
    }

  /* an IV of 16 bytes, no AAD, a tag of 8 bytes, and the calls in the wrong order */
  {
    CCCryptorRef c;
    size_t taglen = 8;

    CCCryptorCreateWithMode(kCCEncrypt, 11, kCCAlgorithmAES, 0, NULL, key, 16, NULL, 0, 0, 0, &c);
    printf("encrypt before the IV: %d\n", CCCryptorGCMEncrypt(c, data, 10, out));
    printf("iv of 16: %d\n", CCCryptorGCMAddIV(c, iv, 16));
    CCCryptorGCMEncrypt(c, data, 10, out);
    printf("AAD after data: %d\n", CCCryptorGCMAddAAD(c, aad, 4));
    printf("final: %d %zu ", CCCryptorGCMFinal(c, tag, &taglen), taglen);
    hex(tag, 8);
    CCCryptorRelease(c);
  }

  return 0;
}
