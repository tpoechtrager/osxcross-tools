// Wide characters of the en_US.UTF-8 locale. The program prints what it finds, and selftest.sh runs it on the
// host as well (glibc) and compares the two outputs. What macOS does differently from glibc (UTF-16 without a
// mark, the collation of en_US, the longest UTF-8 character) is not in it, see locale-mb and locale-iconv. The code points are samples from the scripts and the
// special cases whose classes do not change from one Unicode version to the next; the whole range is
// compared with FULL=1 (not part of the test: it depends on the version of the host's library).
#ifndef __APPLE__
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <iconv.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>

static const unsigned cps[] = {
    0x0, 0x9, 0xa, 0x1f, 0x20, 0x21, 0x2f, 0x30, 0x39, 0x3a, 0x40, 0x41, 0x46, 0x47, 0x5a, 0x5b, 0x60, 0x61, 0x66, 0x7a, 0x7e, 0x7f,
    0x80, 0x85, 0x9f, 0xa0, 0xa1, 0xa9, 0xaa, 0xad, 0xb2, 0xb5, 0xb7, 0xba, 0xbf, 0xc0, 0xd6, 0xd7, 0xd8, 0xdf, 0xe0, 0xe9, 0xf7,
    0xff, 0x100, 0x101, 0x130, 0x131, 0x138, 0x149, 0x17f, 0x180, 0x1c4, 0x1c5, 0x1c6, 0x1f1, 0x1f2, 0x1f3, 0x250, 0x2b0, 0x2c6,
    0x300, 0x301, 0x36f, 0x370, 0x386, 0x391, 0x3a3, 0x3a9, 0x3b1, 0x3c2, 0x3c3, 0x3c9, 0x3d0, 0x400, 0x410, 0x42f, 0x430, 0x44f,
    0x450, 0x483, 0x4c0, 0x4cf, 0x531, 0x561, 0x5b0, 0x5d0, 0x5ea, 0x600, 0x627, 0x64b, 0x660, 0x6f0, 0x900, 0x905, 0x93c, 0x966,
    0xe01, 0xe31, 0xe50, 0x10a0, 0x10d0, 0x1100, 0x115f, 0x1160, 0x1e00, 0x1e01, 0x1e9e, 0x1ea0, 0x1f00, 0x1f08, 0x1f88, 0x1fbc,
    0x2000, 0x200a, 0x200b, 0x200c, 0x200d, 0x200e, 0x2010, 0x2013, 0x2018, 0x2028, 0x2029, 0x202f, 0x2030, 0x205f, 0x2060, 0x20ac,
    0x2100, 0x2160, 0x2170, 0x2190, 0x2200, 0x2460, 0x24b6, 0x24d0, 0x2500, 0x25a0, 0x2600, 0x2700, 0x2c00, 0x2c30, 0x2e80, 0x2f00,
    0x3000, 0x3001, 0x3041, 0x3099, 0x30a1, 0x3105, 0x3131, 0x3190, 0x3200, 0x3400, 0x4dbf, 0x4dc0, 0x4e00, 0x4e2d, 0x9fff, 0xa000,
    0xa960, 0xac00, 0xd55c, 0xd7a3, 0xd7b0, 0xd7ff, 0xd800, 0xdb7f, 0xdbff, 0xdc00, 0xdfff, 0xe000, 0xf8ff, 0xf900, 0xfb00, 0xfb1d,
    0xfdd0, 0xfe00, 0xfe0f, 0xfe20, 0xfe30, 0xfe50, 0xfeff, 0xff01, 0xff10, 0xff21, 0xff41, 0xff5e, 0xff61, 0xff9f, 0xffe0, 0xffe6,
    0xffe8, 0xfff9, 0xfffd, 0xfffe, 0xffff, 0x10000, 0x10400, 0x10428, 0x1d400, 0x1f300, 0x1f600, 0x1f1e6, 0x20000, 0x2a6df,
    0x2f800, 0x3134a, 0xe0001, 0xe0100, 0xe01ef, 0xf0000, 0xffffd, 0x10ffff};

static void classes(void) {
  for (unsigned i = 0; i < sizeof cps / sizeof *cps; i++) {
    wint_t c = cps[i];

    printf("%05X a%d b%d c%d d%d g%d l%d p%d s%d u%d r%d x%d w%d U%X L%X\n", c, !!iswalpha(c), !!iswblank(c), !!iswcntrl(c),
           !!iswdigit(c), !!iswgraph(c), !!iswlower(c), !!iswprint(c) ? 1 : 0, !!iswspace(c), !!iswupper(c), !!iswpunct(c),
           !!iswxdigit(c), wcwidth((wchar_t)c), (unsigned)towupper(c), (unsigned)towlower(c));
    // The same through wctype and wctrans.
    printf("   %d%d%d %X %X\n", !!iswctype(c, wctype("alpha")), !!iswctype(c, wctype("upper")),
           !!iswctype(c, wctype("punct")), (unsigned)towctrans(c, wctrans("toupper")),
           (unsigned)towctrans(c, wctrans("tolower")));
  }
  printf("wctype unknown %d, wctrans unknown %d\n", wctype("nonsense") == 0, wctrans("nonsense") == 0);
}

static void widths(void) {
  static const wchar_t* const s[] = {L"", L"abc", L"a\x4e2d\x6587z", L"e\x301", L"\xff21\xff22", L"\x1f600x", L"\x7f", L"a\x80", L"\xac00\x1100\x1160"};

  for (unsigned i = 0; i < sizeof s / sizeof *s; i++)
    printf("wcswidth %u: %d %d\n", i, wcswidth(s[i], 100), wcswidth(s[i], 1));
}

static void hex(const char* b, size_t n) {
  for (size_t i = 0; i < n; i++)
    printf("%02x", (unsigned char)b[i]);
}

static void multibyte(void) {
  static const char* const seq[] = {"a",     "\xc3\xa9", "\xe2\x82\xac", "\xf0\x9f\x98\x80", "\xf4\x8f\xbf\xbf", "\xc0\x80",
                                    "\xc1\xbf", "\xe0\x80\x80", "\xe0\x9f\xbf", "\xed\xa0\x80", "\xed\xbf\xbf", "\xed\x9f\xbf",
                                    "\xf0\x80\x80\x80", "\xf0\x8f\xbf\xbf",
                                    "\x80", "\xbf", "\xfe", "\xff", "\xc3", "\xe2\x82", "\xf0\x9f\x98", "\xc3\x28", "\xe2\x28\xa1",
                                    "\xef\xbf\xbe", "\xef\xbf\xbf"};

  for (unsigned i = 0; i < sizeof seq / sizeof *seq; i++) {
    mbstate_t st;
    wchar_t wc = 0x7777;
    size_t r;

    memset(&st, 0, sizeof st);
    r = mbrtowc(&wc, seq[i], strlen(seq[i]), &st);
    printf("mbrtowc %u: ", i);
    if (r == (size_t)-1)
      printf("EILSEQ errno=%d\n", errno == EILSEQ);
    else if (r == (size_t)-2)
      printf("incomplete\n");
    else
      printf("%lu %X\n", r, (unsigned)wc);
    printf("mblen %u: %d\n", i, mblen(seq[i], strlen(seq[i])));
    {
      wchar_t w[8];
      size_t n = mbstowcs(w, seq[i], 8);

      printf("mbstowcs %u: %s", i, n == (size_t)-1 ? "error" : "");
      if (n != (size_t)-1)
        printf("%lu %X", n, n ? (unsigned)w[0] : 0);
      printf("\n");
    }
  }
  for (unsigned i = 0; i < sizeof cps / sizeof *cps; i++) {
    char b[16];
    size_t n = wcrtomb(b, (wchar_t)cps[i], NULL);

    printf("wcrtomb %05X: ", cps[i]);
    if (n == (size_t)-1)
      printf("EILSEQ\n");
    else {
      wchar_t back = 0;
      mbstate_t st;

      memset(&st, 0, sizeof st);
      hex(b, n);
      printf(" %d\n", mbrtowc(&back, b, n, &st) == n && back == (wchar_t)cps[i]);
      printf("  wctomb %d btowc %X wctob %d\n", wctomb(b, (wchar_t)cps[i]), (unsigned)btowc(cps[i] & 0xff), wctob(cps[i]));
    }
  }
  {
    // Partial progress of the string functions.
    const char* s = "a\xc3\xa9\xe2\x82\xac" "z";
    const wchar_t* ws = L"a\xe9\x20ac" L"z";
    mbstate_t st;
    wchar_t w[8];
    char b[16];

    memset(&st, 0, sizeof st);
    for (size_t len = 0; len <= 5; len++) {
      const char* p = s;
      size_t r = mbsrtowcs(w, &p, len, &st);

      printf("mbsrtowcs %lu: %lu %ld\n", len, r, p ? p - s : -1);
    }
    for (size_t len = 0; len <= 9; len++) {
      const wchar_t* p = ws;
      size_t r = wcsrtombs(b, &p, len, &st);

      printf("wcsrtombs %lu: %lu %ld\n", len, r, p ? p - ws : -1);
    }
    printf("sizes %lu %lu\n", mbstowcs(NULL, s, 0), wcstombs(NULL, ws, 0));
    {
      const wchar_t* e = L"a\xd800z";
      const wchar_t* p = e;

      printf("wcsrtombs bad: %d\n", wcsrtombs(b, &p, 16, &st) == (size_t)-1);
      p = e;
      printf("wcstombs bad: %d\n", wcstombs(b, p, 16) == (size_t)-1);
    }
    {
      const char* e = "a\xc3(z";
      const char* p = e;

      printf("mbsrtowcs bad: %d\n", mbsrtowcs(w, &p, 8, &st) == (size_t)-1);
    }
  }
}

static void strings(void) {
  wchar_t b[32];
  wchar_t* save;
  wchar_t t[] = L" ,a,,bc ;d";

  printf("wcslen %lu\n", wcslen(L"a\x4e2d\x1f600"));
  wcscpy(b, L"hello");
  wcscat(b, L" world");
  printf("cat %lu %d\n", wcslen(b), wcscmp(b, L"hello world"));
  wcsncpy(b, L"ab", 5);
  printf("ncpy %d %d %d %d\n", b[0] == 'a', b[1] == 'b', b[2] == 0, b[4] == 0);
  wcsncat(b, L"cdef", 2);
  printf("ncat %lu %d\n", wcslen(b), wcscmp(b, L"abcd"));
  printf("cmp %d %d %d %d\n", wcscmp(L"a", L"b") < 0, wcscmp(L"b", L"a") > 0, wcscmp(L"a", L"a"), wcscmp(L"a", L"ab") < 0);
  printf("cmp2 %d %d\n", wcscmp(L"\x20ac", L"z") > 0, wcscmp(L"\x1f600", L"\xffff") > 0);
  printf("ncmp %d %d %d\n", wcsncmp(L"abc", L"abd", 2), wcsncmp(L"abc", L"abd", 3) < 0, wcsncmp(L"", L"", 5));
  printf("chr %ld %ld %ld %d\n", wcschr(L"a\x4e2d" L"b", 0x4e2d) - L"a\x4e2d" L"b", wcsrchr(L"abab", 'a') - L"abab", wcschr(L"abc", 0) - L"abc",
         wcschr(L"abc", 'x') == NULL);
  printf("str %ld %d\n", wcsstr(L"abcabd", L"abd") - L"abcabd", wcsstr(L"abc", L"x") == NULL);
  printf("span %lu %lu %ld\n", wcsspn(L"aabbc", L"ab"), wcscspn(L"aabbc", L"bc"), wcspbrk(L"hello", L"lo") - L"hello");
  for (wchar_t* tok = wcstok(t, L" ,;", &save); tok; tok = wcstok(NULL, L" ,;", &save))
    printf("tok %lu %X\n", wcslen(tok), (unsigned)tok[0]);
  printf("coll %d %d %d\n", wcscoll(L"a", L"b") < 0, strcoll("a", "b") < 0, strcoll("a", "a"));
  {
    static wchar_t num[] = L"  -123abc", dbl[] = L"2.5e2x";
    wchar_t* e;
    long l = wcstol(num, &e, 10);
    double d;

    printf("wcstol %ld %ld\n", l, (long)(e - num));
    printf("wcstol16 %lx\n", wcstol(L"0x1F", NULL, 16));
    d = wcstod(dbl, &e);
    printf("wcstod %g %ld\n", d, (long)(e - dbl));
  }
}

static void conv(const char* to, const char* from, const char* in, size_t inlen, size_t outsize) {
  iconv_t cd = iconv_open(to, from);
  char out[64];
  char* ip = (char*)in;
  char* op = out;
  size_t il = inlen, ol = outsize, r;

  printf("iconv %s <- %s: ", to, from);
  if (cd == (iconv_t)-1) {
    printf("open failed errno=%d\n", errno == EINVAL);
    return;
  }
  errno = 0;
  r = iconv(cd, &ip, &il, &op, &ol);
  printf("%s consumed=%ld written=%ld left=%lu errno=%d ", r == (size_t)-1 ? "-1" : "ok", ip - in, op - out, il,
         errno == EILSEQ ? 84 : errno == EINVAL ? 22 : errno == E2BIG ? 7 : errno);
  hex(out, op - out);
  printf("\n");
  iconv_close(cd);
}

static void iconvs(void) {
  static const char u8[] = "a\xc3\xa9\xe2\x82\xac\xf0\x9f\x98\x80";
  static const char l1[] = "a\xe9z";
  static const char* const to[] = {"UTF-16LE", "UTF-16BE", "UTF-32LE", "UTF-32BE", "UTF-8", "ISO-8859-1", "ASCII", "latin1", "utf8"};

  for (unsigned i = 0; i < sizeof to / sizeof *to; i++) {
    conv(to[i], "UTF-8", u8, sizeof u8 - 1, 40);
    conv(to[i], "UTF-8", u8, sizeof u8 - 1, 5);
  }
  conv("UTF-8", "ISO-8859-1", l1, 3, 20);
  conv("UTF-8", "UTF-16LE", "a\0\xac\x20\x3d\xd8\x00\xde", 8, 20);
  conv("UTF-8", "UTF-16BE", "\0a\x20\xac\xd8\x3d\xde\x00", 8, 20);
  conv("UTF-8", "UTF-16", "\xff\xfe" "a\0\xac\x20", 6, 20);      // with a byte order mark
  conv("UTF-8", "UTF-16", "\xfe\xff\0a\x20\xac", 6, 20);
  conv("UTF-8", "UTF-32", "\xff\xfe\0\0" "a\0\0\0", 8, 20);
  conv("UTF-8", "UTF-32BE", "\0\x01\xf6\x00", 4, 20);
  conv("UTF-8", "UTF-8", "\xc3", 1, 20);                // incomplete
  conv("UTF-8", "UTF-8", "a\xc0\x80", 3, 20);           // invalid after a
  conv("UTF-8", "UTF-8", "a\xed\xa0\x80", 4, 20);       // surrogate
  conv("UTF-8", "UTF-16LE", "\x00\xd8", 2, 20);          // lone surrogate (incomplete)
  conv("UTF-8", "UTF-16LE", "\x00\xdc\x00\x00", 4, 20);  // lone low surrogate
  conv("UTF-8", "UTF-32LE", "\x00\x00\x11\x00", 4, 20);  // above U+10FFFF
  conv("ASCII", "ISO-8859-1", l1, 3, 20);
  conv("UTF-16LE", "ISO-8859-1", l1, 3, 20);
  conv("UTF-8", "nonsense", "a", 1, 8);
  conv("nonsense", "UTF-8", "a", 1, 8);
}

int main(void) {
  if (!setlocale(LC_ALL, "en_US.UTF-8")) {
    printf("no en_US.UTF-8\n");
    return 2;
  }
  classes();
  widths();
  multibyte();
  strings();
  iconvs();
  if (getenv("FULL")) {
    unsigned long h = 5381;

    for (unsigned c = 0; c < 0x110000; c++) {
      unsigned v = (iswalpha(c) ? 1 : 0) | (iswblank(c) ? 2 : 0) | (iswcntrl(c) ? 4 : 0) | (iswgraph(c) ? 8 : 0) |
                   (iswlower(c) ? 16 : 0) | (iswprint(c) ? 32 : 0) | (iswpunct(c) ? 64 : 0) | (iswspace(c) ? 128 : 0) |
                   (iswupper(c) ? 256 : 0) | (iswdigit(c) ? 512 : 0) | (iswxdigit(c) ? 1024 : 0);
      char b[8];
      int w = wcwidth(c);

      h = (h * 33 + v) & 0xffffffff;
      h = (h * 33 + (unsigned)towupper(c)) & 0xffffffff;
      h = (h * 33 + (unsigned)towlower(c)) & 0xffffffff;
      h = (h * 33 + (unsigned)(w + 1)) & 0xffffffff;
      h = (h * 33 + (wcrtomb(b, (wchar_t)c, NULL) == (size_t)-1 ? 0 : 1)) & 0xffffffff;
    }
    printf("full hash %lx\n", h);
  }
  return 0;
}
