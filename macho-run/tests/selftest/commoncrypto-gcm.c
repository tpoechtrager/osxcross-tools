/* CCCryptorGCMOneshotEncrypt and CCCryptorGCMOneshotDecrypt (declared by the SPI header of Apple, not by the SDK).
   The expected output is what macOS 26 prints. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

int CCCryptorGCMOneshotEncrypt(uint32_t alg, const void* key, size_t keyLength, const void* iv, size_t ivLength,
                               const void* aData, size_t aDataLength, const void* dataIn, size_t dataInLength,
                               void* dataOut, void* tagOut, size_t tagLength);
int CCCryptorGCMOneshotDecrypt(uint32_t alg, const void* key, size_t keyLength, const void* iv, size_t ivLength,
                               const void* aData, size_t aDataLength, const void* dataIn, size_t dataInLength,
                               void* dataOut, const void* tagIn, size_t tagLength);

static void hex(const unsigned char* p, size_t n) {
  for (size_t i = 0; i < n; i++)
    printf("%02x", p[i]);
  printf("\n");
}

int main(void) {
  unsigned char key[32], iv[16], aad[40], data[100], out[100], back[100], tag[16];
  static const size_t keys[] = {16, 24, 32}, ivs[] = {12, 8, 16}, datas[] = {0, 1, 15, 16, 17, 64, 100}, aads[] = {0, 5, 16, 40};

  for (int i = 0; i < 32; i++)
    key[i] = (unsigned char)(i * 7 + 1);
  for (int i = 0; i < 16; i++)
    iv[i] = (unsigned char)(i + 100);
  for (int i = 0; i < 40; i++)
    aad[i] = (unsigned char)(i * 3);
  for (int i = 0; i < 100; i++)
    data[i] = (unsigned char)(i * 5 + 2);

  for (int k = 0; k < 3; k++)
    for (int v = 0; v < 3; v++)
      for (int d = 0; d < 7; d++)
        for (int a = 0; a < 4; a++) {
          int st = CCCryptorGCMOneshotEncrypt(0, key, keys[k], iv, ivs[v], aad, aads[a], data, datas[d], out, tag, 16);

          printf("key %zu iv %zu data %zu aad %zu: %d ", keys[k], ivs[v], datas[d], aads[a], st);
          hex(out, datas[d]);
          hex(tag, 16);
          st = CCCryptorGCMOneshotDecrypt(0, key, keys[k], iv, ivs[v], aad, aads[a], out, datas[d], back, tag, 16);
          printf("  decrypt %d %s\n", st, memcmp(back, data, datas[d]) == 0 ? "same" : "DIFFERENT");
        }

  /* a wrong tag, and a short tag */
  CCCryptorGCMOneshotEncrypt(0, key, 16, iv, 12, aad, 5, data, 20, out, tag, 16);
  tag[0] ^= 1;
  memset(back, 0xaa, sizeof back);
  printf("wrong tag: %d, output %s\n", CCCryptorGCMOneshotDecrypt(0, key, 16, iv, 12, aad, 5, out, 20, back, tag, 16),
         back[0] == 0xaa ? "untouched" : "written");
  tag[0] ^= 1;
  CCCryptorGCMOneshotEncrypt(0, key, 16, iv, 12, aad, 5, data, 20, out, tag, 12);
  printf("tag of 12 bytes: ");
  hex(tag, 12);
  printf("short tag decrypt: %d\n", CCCryptorGCMOneshotDecrypt(0, key, 16, iv, 12, aad, 5, out, 20, back, tag, 12));
  printf("bad key size: %d\n", CCCryptorGCMOneshotEncrypt(0, key, 15, iv, 12, aad, 5, data, 20, out, tag, 16));
  return 0;
}
