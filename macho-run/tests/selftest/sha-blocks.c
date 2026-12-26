/* SHA-1 and SHA-256 (CommonCrypto and corecrypto): the NIST examples of FIPS 180-2 and every length up to 300 bytes,
   with expected values of Python's hashlib. On x86 once more without the SHA extensions, where the CPU has them. */
#include <CommonCrypto/CommonDigest.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int CCDigest(int algorithm, const void* data, size_t len, unsigned char* out); /* kCCDigestSHA1 8, SHA256 10 */

static const char two_blocks[] = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
static const char four_blocks[] = "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnop"
                                  "qrsmnopqrstnopqrstu";
/* "", "abc", two_blocks, four_blocks and a million times "a". */
static const char* const examples[5][2] = {
    {"da39a3ee5e6b4b0d3255bfef95601890afd80709", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
    {"a9993e364706816aba3e25717850c26c9cd0d89d", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"},
    {"84983e441c3bd26ebaae4aa1f95129e5e54670f1", "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"},
    {"a49b2446a02c645bf419f995b67091253a04a259", "cf5b16a778af8380036ce59e7b0492370b249b11e8f07a51afac45037afee9d1"},
    {"34aa973cd4c4daa4f61eeb2bdbad27316534016f", "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"},
};
/* SHA-256 of the SHA-1 or SHA-256 digests of the first 0 to 299 bytes of the data. */
static const char* const lengths[2] = {"0da79a84a04dd3d58943db9075ffb578b9c9e0758c837bb7edf2fe6946907dc8",
                                       "7b074096cabb18dd0d1b468a173cb2f97f80e952525bca29542e606fd6d0753a"};

static int same(const unsigned char* md, size_t n, const char* hex) {
  char s[65];

  for (size_t i = 0; i < n; i++)
    snprintf(s + 2 * i, 3, "%02x", md[i]);
  return !strcmp(s, hex);
}

static int check(void) {
  static char million[1000000];
  static unsigned char data[321], all[300 * 32];
  const char* msg[5] = {"", "abc", two_blocks, four_blocks, million};
  unsigned char md[32];

  memset(million, 'a', sizeof million);
  for (int i = 0; i < 320; i++)
    data[i + 1] = (unsigned char)(i * 7 + 3); /* the hashed bytes start at an odd address */

  for (int i = 0; i < 5; i++) {
    CC_LONG n = i == 4 ? (CC_LONG)sizeof million : (CC_LONG)strlen(msg[i]);

    CC_SHA1(msg[i], n, md);
    if (!same(md, 20, examples[i][0]))
      return 1;
    CC_SHA256(msg[i], n, md);
    if (!same(md, 32, examples[i][1]))
      return 2;
    if (CCDigest(8, msg[i], n, md) || !same(md, 20, examples[i][0]))
      return 3;
    if (CCDigest(10, msg[i], n, md) || !same(md, 32, examples[i][1]))
      return 4;
  }

  for (int alg = 0; alg < 2; alg++) {
    size_t size = alg ? 32 : 20;

    for (CC_LONG n = 0; n < 300; n++) {
      if (alg)
        CC_SHA256(data + 1, n, all + n * size);
      else
        CC_SHA1(data + 1, n, all + n * size);
    }
    CC_SHA256(all, (CC_LONG)(300 * size), md);
    if (!same(md, 32, lengths[alg]))
      return 5 + alg;

    /* The same through corecrypto. */
    memset(all, 0, sizeof all);
    for (CC_LONG n = 0; n < 300; n++)
      if (CCDigest(alg ? 10 : 8, data + 1, n, all + n * size))
        return 7 + alg;
    CC_SHA256(all, (CC_LONG)(300 * size), md);
    if (!same(md, 32, lengths[alg]))
      return 7 + alg;
  }
  return 0;
}

int main(void) {
  int r = check();
#if defined(__x86_64__) || defined(__i386__)
  extern unsigned mrun_sha_state; /* sha.c: 1 the plain code, 2 the SHA extensions */

  printf("SHA extensions: %s\n", mrun_sha_state == 2 ? "yes" : "no");
  /* selftest.sh sets HOST_SHA for a native run on a host with the extensions: that code must have run above. */
  if (!r && getenv("HOST_SHA") && mrun_sha_state != 2)
    r = 9;
  if (!r && mrun_sha_state == 2) {
    mrun_sha_state = 1;
    r = check();
    if (r)
      r += 10;
  }
#endif
  return r;
}
