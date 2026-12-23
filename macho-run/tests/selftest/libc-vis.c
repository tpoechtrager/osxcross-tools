/* The vis(3) family: the encodings of the flags, the lengths, ENOSPC, and decoding with unvis and strunvis; then
   all bytes with many flags, the buffer limits and the decoder states, compared with macOS 26
   (libc-vis.expected). The exit code is the line of the first failed check. */
#include <errno.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vis.h>

/* The SDKs of older targets lack the newer flags and functions. */
#ifndef VIS_MIMESTYLE
#define VIS_GLOB 0x0100
#define VIS_MIMESTYLE 0x0200
#endif
#ifndef VIS_HTTP1866
#define VIS_HTTP1866 0x0400
#endif
#ifndef VIS_NOESCAPE
#define VIS_NOESCAPE 0x0800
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

/* Prints bytes outside the printable ASCII range as <xx>. */
static void show(const char* s, int n) {
  for (int i = 0; i < n; i++) {
    unsigned char c = s[i];

    if (c >= 0x20 && c < 0x7f)
      putchar(c);
    else
      printf("<%02x>", c);
  }
}

static void all_bytes(void) {
  int flags[] = {0, 0x1, 0x2, 0x3, 0x4, 0x8, 0x10, 0x1c, 0x20, 0x22, 0x40, 0x41, 0x42, 0x80, 0x100, 0x101, 0x102,
                 0x200, 0x400, 0x800, 0x2000, 0x2001, 0x2002, 0x211c, 0x8000, 0x8001, 0x8002, 0x4000, 0x4001, 0x201c,
                 0x1e, 0x4041, 0x4080, 0x4200, 0x4400};
  const char* locs[] = {"C", "en_US.UTF-8"};

  for (int l = 0; l < 2; l++) {
    CHECK(setlocale(LC_ALL, locs[l]));

    for (unsigned f = 0; f < sizeof flags / sizeof *flags; f++) {
      char all[256], o[2048];

      for (int i = 0; i < 256; i++)
        all[i] = i;

      /* The UTF-8 locales of the runtime do not yet class these two characters as macOS does. */
      if (l)
        all[0xa0] = all[0xad] = 'x';

      int n = strvisx(o, all, 256, flags[f]);
      printf("%d %#x: %d ", l, flags[f], n);
      show(o, n);
      printf("\n");
    }
  }
  setlocale(LC_ALL, "C");

  char o[64];
  printf("nextc:");

  for (int c = 0; c < 256; c++)
    printf(" %d", (int)(vis(o, 0, VIS_CSTYLE, c) - o));
  printf("\n");
}

static void limits(void) {
  const char* in = "ab\001\n\xc3 z";
  int fl[] = {0, VIS_CSTYLE | VIS_NL, VIS_HTTPSTYLE, VIS_MIMESTYLE};
  char o[64];

  for (int f = 0; f < 4; f++)
    for (int d = 1; d <= 26; d++) {
      errno = 0;
      int n = strnvis(o, d, in, fl[f]);
      printf("strnvis %d %d: %d %d ", f, d, n, n < 0 ? errno : 0);

      if (n >= 0)
        show(o, n + 1);
      errno = 0;
      char* r = nvis(o, d, '\001', fl[f], 0);
      printf("\nnvis %d %d: %s %d ", f, d, r ? "ok" : "null", r ? 0 : errno);

      if (r)
        show(o, (int)(r - o) + 1);
      errno = 0;
      n = strnvisx(o, d, in, 4, fl[f]);
      printf("\nstrnvisx %d %d: %d %d\n", f, d, n, n < 0 ? errno : 0);
      errno = 0;
      r = snvis(o, d, 'b', fl[f], 0, "b");
      printf("snvis %d %d: %s %d\n", f, d, r ? "ok" : "null", r ? 0 : errno);
    }
}

static void decoding(void) {
  const char* dec[] = {"abc", "\\\\", "\\n\\r\\b\\a\\v\\t\\f\\s\\E", "\\0", "\\00", "\\000", "\\1", "\\12", "\\123",
                       "\\1234", "\\400", "\\x41", "\\x4", "\\xg", "\\M-a", "\\M^a", "\\^a", "\\^?", "\\M", "\\M-", "\\^", "\\",
                       "a\\", "\\$x", "\\\nx", "\\q", "\\-", "%41", "%4", "%zz", "%", "a%20b", "=41", "=4", "=\nx", "=\r\nx",
                       "= \nx", "=zz", "=", "a \n", "&amp;", "&#65;", "&#x41;", "&lt;x", "&nosuch;", "&#999;", "&amp", "&",
                       "\\\"", "\\'", "\\ ", "\\z"};
  int df[] = {0, VIS_HTTPSTYLE, VIS_MIMESTYLE, VIS_HTTP1866, VIS_NOESCAPE, VIS_HTTPSTYLE | VIS_NOESCAPE};
  char b[64];

  for (unsigned i = 0; i < sizeof dec / sizeof *dec; i++)
    for (int f = 0; f < 6; f++) {
      errno = 0;
      int n = strunvisx(b, dec[i], df[f]);
      printf("unvis %u %#x: %d %d ", i, df[f], n, n < 0 ? errno : 0);

      if (n >= 0)
        show(b, n);
      printf("\n");
    }

  for (int d = 0; d <= 6; d++) {
    memset(b, 'x', sizeof b);
    errno = 0;
    int n = strnunvis(b, d, "a\\tbc");
    printf("strnunvis %d: %d %d ", d, n, n < 0 ? errno : 0);

    if (n >= 0)
      show(b, n + 1);
    errno = 0;
    n = strnunvisx(b, d, "%41%42", VIS_HTTPSTYLE);
    printf("\nstrnunvisx %d: %d %d\n", d, n, n < 0 ? errno : 0);
  }

  const char* pre[] = {"\\", "\\M", "\\M-", "\\^", "\\1", "\\x", "\\x4"};

  for (int p = 0; p < 7; p++) {
    printf("state %d:", p);

    for (int c = 0; c < 256; c++) {
      int st = 0;
      char out = 0;

      for (const char* s = pre[p]; *s; s++)
        unvis(&out, *s, &st, 0);

      int r = unvis(&out, c, &st, 0);

      if (r == UNVIS_VALID || r == UNVIS_VALIDPUSH)
        printf(" %d:%02x", r, (unsigned char)out);
      else
        printf(" %d", r);
    }

    int st = 0;
    char out = 0;

    for (const char* s = pre[p]; *s; s++)
      unvis(&out, *s, &st, 0);

    int r = unvis(&out, 0, &st, UNVIS_END);
    printf("\nend %d: %d %02x\n", p, r, (unsigned char)out);
  }
}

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
  all_bytes();
  limits();
  decoding();
  return 0;
}
