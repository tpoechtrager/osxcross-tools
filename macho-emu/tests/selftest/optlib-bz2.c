// A program that links /usr/lib/libbz2.1.0.dylib (OPTLIBS=bz2): compress and decompress a buffer and a file. SDKs
// without bzlib.h get declarations here. The exit code is the number of the first failed check.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#if __has_include(<bzlib.h>)
#include <bzlib.h>
#else
typedef void BZFILE;
#define BZ_OK 0
extern int BZ2_bzBuffToBuffCompress(char*, unsigned*, char*, unsigned, int, int, int);
extern int BZ2_bzBuffToBuffDecompress(char*, unsigned*, char*, unsigned, int, int);
extern BZFILE* BZ2_bzopen(const char*, const char*);
extern int BZ2_bzread(BZFILE*, void*, int);
extern int BZ2_bzwrite(BZFILE*, void*, int);
extern void BZ2_bzclose(BZFILE*);
extern const char* BZ2_bzlibVersion(void);
#endif

static int n;
#define CHECK(c)   \
  do {             \
    n++;           \
    if (!(c))      \
      return n;    \
  } while (0)

int main(void) {
  static char text[200000], packed[210000], back[200000];

  for (int i = 0; i < (int)sizeof text; i++)
    text[i] = "the quick brown fox jumps over the lazy dog "[(i + i / 1000) % 44];
  unsigned plen = sizeof packed, blen = sizeof back;
  CHECK(BZ2_bzBuffToBuffCompress(packed, &plen, text, sizeof text, 9, 0, 0) == BZ_OK && plen < 4000);
  CHECK(BZ2_bzBuffToBuffDecompress(back, &blen, packed, plen, 0, 0) == BZ_OK && blen == sizeof text);
  CHECK(!memcmp(back, text, blen));
  CHECK(!strncmp(BZ2_bzlibVersion(), "1.0.8", 5));

  BZFILE* f = BZ2_bzopen("optlib.bz2", "wb");
  CHECK(f && BZ2_bzwrite(f, text, sizeof text) == sizeof text);
  BZ2_bzclose(f);
  memset(back, 0, sizeof back);
  f = BZ2_bzopen("optlib.bz2", "rb");
  CHECK(f);
  int got = 0, r;
  while ((r = BZ2_bzread(f, back + got, sizeof back - got)) > 0)
    got += r;
  BZ2_bzclose(f);
  CHECK(got == sizeof text && !memcmp(back, text, got));
  unlink("optlib.bz2");
  return 0;
}
