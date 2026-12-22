/* The vis(3) family: the encodings of the flags, the lengths, ENOSPC, and decoding with unvis and strunvis. The exit
   code is the line of the first failed check. */
#include <errno.h>
#include <locale.h>
#include <stdlib.h>
#include <string.h>
#include <vis.h>

/* The SDKs of older targets lack the newer flags and functions. */
#ifndef VIS_MIMESTYLE
#define VIS_GLOB 0x0100
#define VIS_MIMESTYLE 0x0200
#endif
char* nvis(char*, size_t, int, int, int);
char* svis(char*, int, int, int, const char*);
char* snvis(char*, size_t, int, int, int, const char*);
int stravis(char**, const char*, int);
int strnvis(char*, size_t, const char*, int);
int strsvis(char*, const char*, int, const char*);
int strsnvis(char*, size_t, const char*, int, const char*);
int strnvisx(char*, size_t, const char*, size_t, int);
int strenvisx(char*, size_t, const char*, size_t, int, int*);
int strsvisx(char*, const char*, size_t, int, const char*);
int strsnvisx(char*, size_t, const char*, size_t, int, const char*);
int strsenvisx(char*, size_t, const char*, size_t, int, const char*, int*);
int strnunvis(char*, size_t, const char*);
int strnunvisx(char*, size_t, const char*, int);

#define CHECK(c)           \
  do {                     \
    if (!(c))              \
      exit(__LINE__ % 100 + 1); \
  } while (0)

static const char in[] = "a b\n\t\\\001\177\200*\"#";

static void is(int line, int flags, const char* want) {
  char o[128], back[128];
  int n = strvis(o, in, flags), m = strunvisx(back, o, flags & (VIS_HTTPSTYLE | VIS_MIMESTYLE));

  if (n != (int)strlen(want) || strcmp(o, want) || m != (int)sizeof in - 1 || memcmp(back, in, sizeof in))
    exit(line % 100 + 1);
}

#define IS(f, w) is(__LINE__, f, w)

int main(void) {
  IS(0, "a b\n\t\\134\\^A\\^?\\M^@*\"#");
  IS(VIS_CSTYLE | VIS_WHITE, "a\\sb\\n\\t\\\\\\^A\\^?\\M^@*\"#");
  IS(VIS_OCTAL | VIS_WHITE, "a\\040b\\012\\011\\134\\001\\177\\200*\"#");
  IS(VIS_HTTPSTYLE, "a%20b%0a%09%5c%01%7f%80*%22%23");
  IS(VIS_MIMESTYLE, "a b\n\t=5C=01=7F=80*\"=23");
  IS(VIS_GLOB, "a b\n\t\\134\\^A\\^?\\M^@\\052\"\\043");

  char o[128], b[128];
  CHECK(nvis(o, sizeof o, ' ', VIS_SP | VIS_OCTAL, 0) == o + 4 && !strcmp(o, "\\040"));
  CHECK(vis(o, '\n', VIS_NL, 'x') == o + 4 && !strcmp(o, "\\012"));
  CHECK(svis(o, 'b', 0, 0, "b") == o + 4 && !strcmp(o, "\\142"));
  CHECK(snvis(o, sizeof o, 'b', 0, 0, "a") == o + 1 && !strcmp(o, "b"));
  CHECK(strsvis(o, "abc", 0, "b") == 6 && !strcmp(o, "a\\142c"));
  CHECK(strsvisx(o, "ab\0c", 4, 0, "c") == 10 && !strcmp(o, "ab\\000\\143"));
  CHECK(strvisx(o, "a\0b", 3, 0) == 6 && !strcmp(o, "a\\000b"));
  CHECK(strsnvis(o, sizeof o, "xy", 0, "y") == 5);
  CHECK(strnvisx(o, sizeof o, "xy", 1, 0) == 1);
  CHECK(strsnvisx(o, sizeof o, "xy", 2, 0, "x") == 5);
  int err = 0;
  CHECK(strenvisx(o, sizeof o, "ab", 2, 0, &err) == 2 && !err);
  CHECK(strsenvisx(o, sizeof o, "ab", 2, 0, "a", &err) == 5 && !err);

  errno = 0;
  CHECK(strnvis(o, 4, "\001\002", 0) == -1 && errno == ENOSPC);
  char* a = NULL;
  CHECK(stravis(&a, "x\ny", VIS_NL) == 6 && !strcmp(a, "x\\012y"));
  free(a);

  int state = 0;
  char c = 0;
  CHECK(unvis(&c, '\\', &state, 0) == UNVIS_NOCHAR);
  CHECK(unvis(&c, '^', &state, 0) == UNVIS_NOCHAR);
  CHECK(unvis(&c, 'A', &state, 0) == UNVIS_VALID && c == 1);
  CHECK(strunvis(b, "a\\tb\\101") == 4 && !strcmp(b, "a\tbA"));
  CHECK(strnunvis(b, 2, "abc") == -1);
  CHECK(strnunvisx(b, sizeof b, "%41", VIS_HTTPSTYLE) == 1 && b[0] == 'A');

  CHECK(strvis(o, "\xc3\xa9", 0) == 8 && !strcmp(o, "\\M-C\\M-)"));
  CHECK(setlocale(LC_ALL, "en_US.UTF-8"));
  CHECK(strvis(o, "\xc3\xa9\x01", 0) == 5 && !strcmp(o, "\xc3\xa9\\^A"));
  return 0;
}
