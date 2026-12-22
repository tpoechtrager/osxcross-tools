// Multibyte conversion (libc/locale/multibyte.c) with Darwin's rules: the C locale passes every byte through, a
// UTF-8 locale rejects overlong forms, surrogates and values above U+10FFFF. Exit code 0 when all checks
// pass, else 1 (the line is on stderr).
#include <errno.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <xlocale.h>

#ifndef LC_C_LOCALE // SDKs before iOS 12
#define LC_C_LOCALE ((locale_t)0)
#endif

#define CHECK(c)                                                   \
  do {                                                             \
    if (!(c)) {                                                    \
      fprintf(stderr, "locale-mb: line %d: %s\n", __LINE__, #c);   \
      exit(1);                                                     \
    }                                                              \
  } while (0)

static size_t one(const char* s, size_t n, wchar_t* wc) {
  mbstate_t st;
  memset(&st, 0, sizeof st);
  errno = 0;
  return mbrtowc(wc, s, n, &st);
}

static void c_locale(void) {
  wchar_t wc = 0, w[8];
  char b[8];
  mbstate_t st;
  const char* p;

  CHECK(MB_CUR_MAX == 1);
  CHECK(one("a", 1, &wc) == 1 && wc == 'a');
  CHECK(one("\xe9", 1, &wc) == 1 && wc == 0xe9);          // no EILSEQ: a byte is a character
  CHECK(one("", 1, &wc) == 0 && wc == 0);
  CHECK(one("a", 0, &wc) == (size_t)-2);
  CHECK(mblen("\xff", 1) == 1 && mblen("", 1) == 0 && mblen(NULL, 0) == 0);
  CHECK(mbtowc(&wc, "\x80", 1) == 1 && wc == 0x80);
  CHECK(btowc(0xe9) == 0xe9 && btowc(EOF) == WEOF && wctob(0xe9) == 0xe9 && wctob(0x100) == EOF);
  CHECK(wcrtomb(b, 0xe9, NULL) == 1 && (unsigned char)b[0] == 0xe9);
  errno = 0;
  CHECK(wcrtomb(b, 0x100, NULL) == (size_t)-1 && errno == EILSEQ);
  CHECK(wctomb(b, 0x41) == 1 && b[0] == 'A' && wctomb(NULL, 0) == 0);
  CHECK(wctomb(b, 0x4e00) == -1);
  CHECK(mbstowcs(w, "a\xe9z", 8) == 3 && w[1] == 0xe9 && w[3] == 0);
  CHECK(mbstowcs(NULL, "abcd", 0) == 4);
  CHECK(wcstombs(b, L"a\xe9z", 8) == 3 && (unsigned char)b[1] == 0xe9);
  CHECK(wcstombs(b, L"a\x100", 8) == (size_t)-1);
  memset(&st, 0, sizeof st);
  p = "xy";
  CHECK(mbsrtowcs(w, &p, 8, &st) == 2 && p == NULL && w[2] == 0);
  // Collation in the C locale is by byte value.
  CHECK(strcoll("a", "b") < 0 && strcoll("\xe9", "z") > 0 && strcoll("x", "x") == 0);
  CHECK(wcscoll(L"a", L"b") < 0 && wcscoll(L"\xe9", L"z") > 0);
  CHECK(strxfrm(b, "abc", 8) == 3 && !strcmp(b, "abc") && strxfrm(b, "abcdef", 4) == 6 && !strcmp(b, "abc"));
  CHECK(strxfrm(NULL, "abcd", 0) == 4 && wcsxfrm(w, L"abc", 8) == 3 && w[2] == 'c' && w[3] == 0);
}

static void utf8_valid(void) {
  wchar_t wc, w[16];
  char b[16];
  mbstate_t st;
  const char* p;
  const wchar_t* wp;

  CHECK(MB_CUR_MAX == 4);
  CHECK(one("a", 1, &wc) == 1 && wc == 'a');
  CHECK(one("", 1, &wc) == 0);
  CHECK(one("\xc3\xa9", 2, &wc) == 2 && wc == 0xe9);
  CHECK(one("\xe2\x82\xac", 3, &wc) == 3 && wc == 0x20ac);
  CHECK(one("\xf0\x9f\x98\x80", 4, &wc) == 4 && wc == 0x1f600);
  CHECK(one("\xf4\x8f\xbf\xbf", 4, &wc) == 4 && wc == 0x10ffff);
  CHECK(one("\xed\x9f\xbf", 3, &wc) == 3 && wc == 0xd7ff);
  CHECK(one("\xee\x80\x80", 3, &wc) == 3 && wc == 0xe000);
  CHECK(one("\xc2\x80", 2, &wc) == 2 && wc == 0x80);
  CHECK(one("\xe0\xa0\x80", 3, &wc) == 3 && wc == 0x800);
  CHECK(one("\xf0\x90\x80\x80", 4, &wc) == 4 && wc == 0x10000);
  // More bytes than the character has: only its own are used.
  CHECK(one("\xc3\xa9zz", 4, &wc) == 2);
  CHECK(one("a\xc3\xa9", 3, &wc) == 1);

  // Invalid: EILSEQ.
  static const char* const bad[] = {"\x80",         "\xbf",         "\xc0\x80",     "\xc1\xbf",     "\xe0\x80\x80",
                                    "\xe0\x9f\xbf", "\xed\xa0\x80", "\xed\xbf\xbf", "\xf0\x80\x80\x80", "\xf0\x8f\xbf\xbf",
                                    "\xf4\x90\x80\x80", "\xf5\x80\x80\x80", "\xf8\x88\x80\x80\x80", "\xfc\x84\x80\x80\x80\x80",
                                    "\xfe",         "\xff",         "\xc3\x28",     "\xe2\x28\xa1", "\xe2\x82\x28",
                                    "\xf0\x28\x8c\xbc", "\xf0\x9f\x28\x80", "\xf0\x9f\x98\x28"};
  for (unsigned i = 0; i < sizeof bad / sizeof *bad; i++) {
    errno = 0;
    CHECK(one(bad[i], strlen(bad[i]) + 1, &wc) == (size_t)-1);
    CHECK(errno == EILSEQ);
  }
  // Truncated: -2, and the state carries on.
  CHECK(one("\xc3", 1, &wc) == (size_t)-2);
  CHECK(one("\xe2\x82", 2, &wc) == (size_t)-2);
  CHECK(one("\xf0\x9f\x98", 3, &wc) == (size_t)-2);
  CHECK(one("\xe0", 1, &wc) == (size_t)-2);
  memset(&st, 0, sizeof st);
  wc = 0;
  CHECK(mbrtowc(&wc, "\xe2", 1, &st) == (size_t)-2 && !mbsinit(&st));
  CHECK(mbrtowc(&wc, "\x82", 1, &st) == (size_t)-2);
  CHECK(mbrtowc(&wc, "\xac", 1, &st) == 1 && wc == 0x20ac && mbsinit(&st));
  // A bad continuation byte in a split sequence fails when it arrives.
  CHECK(mbrtowc(&wc, "\xe2", 1, &st) == (size_t)-2);
  errno = 0;
  CHECK(mbrtowc(&wc, "A", 1, &st) == (size_t)-1 && errno == EILSEQ);
  CHECK(mbrtowc(NULL, NULL, 0, &st) == 0 && mbsinit(&st));
  CHECK(mbsinit(NULL));
  CHECK(mbrlen("\xe2\x82\xac", 3, NULL) == 3);

  // mbtowc and mblen are stateless: a truncated sequence is an error.
  CHECK(mbtowc(&wc, "\xe2\x82\xac", 3) == 3 && wc == 0x20ac);
  CHECK(mbtowc(&wc, "\xe2\x82", 2) == -1);
  CHECK(mblen("\xc3\xa9", 2) == 2 && mblen("", 1) == 0 && mblen("\xff", 1) == -1);
  CHECK(mbtowc(NULL, NULL, 0) == 0);

  // wcrtomb and wctomb.
  CHECK(wcrtomb(b, 'a', NULL) == 1 && b[0] == 'a');
  CHECK(wcrtomb(b, 0xe9, NULL) == 2 && !memcmp(b, "\xc3\xa9", 2));
  CHECK(wcrtomb(b, 0x20ac, NULL) == 3 && !memcmp(b, "\xe2\x82\xac", 3));
  CHECK(wcrtomb(b, 0x1f600, NULL) == 4 && !memcmp(b, "\xf0\x9f\x98\x80", 4));
  CHECK(wcrtomb(b, 0x10ffff, NULL) == 4);
  CHECK(wcrtomb(b, 0x7ff, NULL) == 2 && wcrtomb(b, 0x800, NULL) == 3 && wcrtomb(b, 0xffff, NULL) == 3);
  CHECK(wcrtomb(NULL, 0x20ac, NULL) == 1);
  static const wchar_t badw[] = {0xd800, 0xdbff, 0xdc00, 0xdfff, 0x110000, 0x7fffffff, -1, (wchar_t)0x80000000};
  for (unsigned i = 0; i < sizeof badw / sizeof *badw; i++) {
    errno = 0;
    CHECK(wcrtomb(b, badw[i], NULL) == (size_t)-1 && errno == EILSEQ);
    CHECK(wctomb(b, badw[i]) == -1);
  }
  CHECK(wctomb(b, 0xe9) == 2 && wctomb(NULL, 0) == 0);

  // btowc and wctob: only ASCII is a single byte.
  CHECK(btowc('a') == 'a' && btowc(0xe9) == WEOF && btowc(EOF) == WEOF);
  CHECK(wctob('a') == 'a' && wctob(0xe9) == EOF && wctob(0x20ac) == EOF);

  // Strings.
  CHECK(mbstowcs(w, "a\xc3\xa9\xe2\x82\xac", 16) == 3 && w[0] == 'a' && w[1] == 0xe9 && w[2] == 0x20ac && w[3] == 0);
  CHECK(mbstowcs(NULL, "a\xc3\xa9\xe2\x82\xac", 0) == 3);
  CHECK(mbstowcs(w, "abcd", 2) == 2 && w[0] == 'a' && w[1] == 'b');
  CHECK(mbstowcs(NULL, "a\xc3", 0) == (size_t)-1);
  const char* bad_str = "ab\xff" "cd";
  p = bad_str;
  memset(&st, 0, sizeof st);
  CHECK(mbsrtowcs(w, &p, 16, &st) == (size_t)-1 && p == bad_str + 2);
  p = "abcdef";
  memset(&st, 0, sizeof st);
  CHECK(mbsrtowcs(w, &p, 3, &st) == 3 && !strcmp(p, "def"));
  CHECK(mbsrtowcs(w, &p, 8, &st) == 3 && p == NULL);
  const char* part = "ab\xc3\xa9";
  p = part;
  CHECK(mbsnrtowcs(w, &p, 3, 8, &st) == 2 && p == part + 3 && !mbsinit(&st)); // ends inside the character
  CHECK(mbrtowc(&wc, part + 3, 1, &st) == 1 && wc == 0xe9);
  // wcstombs and wcsrtombs.
  CHECK(wcstombs(b, L"a\x00e9\x20ac", 16) == 6 && !memcmp(b, "a\xc3\xa9\xe2\x82\xac", 7));
  CHECK(wcstombs(NULL, L"a\x00e9\x20ac", 0) == 6);
  CHECK(wcstombs(b, L"a\x00e9\x20ac", 4) == 3);    // the euro sign does not fit
  CHECK(wcstombs(b, L"a\x00e9\x20ac", 5) == 3);
  CHECK(wcstombs(b, L"a\x00e9\x20ac", 6) == 6);
  CHECK(wcstombs(b, L"a\xd800", 8) == (size_t)-1);
  wp = L"abc";
  memset(&st, 0, sizeof st);
  CHECK(wcsrtombs(b, &wp, 8, &st) == 3 && wp == NULL && b[3] == 0);
  wp = L"abcdef";
  CHECK(wcsrtombs(b, &wp, 4, &st) == 4 && *wp == L'e');
  wp = L"a\xe9";
  CHECK(wcsrtombs(NULL, &wp, 0, &st) == 3);
  CHECK(wcsnrtombs(b, &(const wchar_t*){L"abcdef"}, 2, 8, &st) == 2);
}

// Code sets that are not UTF-8: a byte is a character of the same value; its class comes from the code set.
static void single_byte(void) {
  wchar_t wc = 0;
  char b[4];

  CHECK(setlocale(LC_ALL, "de_DE.ISO8859-1"));
  CHECK(MB_CUR_MAX == 1 && one("\xe4", 1, &wc) == 1 && wc == 0xe4);
  CHECK(isalpha(0xe4) && islower(0xe4) && !isupper(0xe4) && toupper(0xe4) == 0xc4 && tolower(0xc4) == 0xe4);
  CHECK(iswalpha(0xe4) && towupper(0xe4) == 0xc4 && !isalpha(0xd7) && ispunct(0xd7) && !isalpha(0xa0));
  CHECK(wcrtomb(b, 0xe4, NULL) == 1 && (unsigned char)b[0] == 0xe4 && wcrtomb(b, 0x100, NULL) == (size_t)-1);
  CHECK(setlocale(LC_ALL, "fr_FR.ISO8859-15"));
  CHECK(isalpha(0xa6) && isupper(0xa6) && tolower(0xa6) == 0xa8); // U+0160 and U+0161 instead of the ISO-8859-1 signs
  CHECK(setlocale(LC_ALL, "pl_PL.ISO8859-2"));
  CHECK(isalpha(0xb1) && islower(0xb1) && toupper(0xb1) == 0xa1 && isupper(0xa1));
  CHECK(setlocale(LC_ALL, "ru_RU.KOI8-R"));
  CHECK(isalpha(0xc1) && islower(0xc1) && toupper(0xc1) == 0xe1);
  CHECK(setlocale(LC_ALL, "ru_RU.CP1251"));
  CHECK(isalpha(0xe0) && islower(0xe0) && toupper(0xe0) == 0xc0);
  // US-ASCII: bytes above 127 are invalid.
  CHECK(setlocale(LC_ALL, "en_US.US-ASCII"));
  CHECK(MB_CUR_MAX == 1 && one("a", 1, &wc) == 1 && one("\xe4", 1, &wc) == (size_t)-1 && errno == EILSEQ);
  CHECK(!isalpha(0xe4) && wcrtomb(b, 0xe4, NULL) == (size_t)-1);
  // Back in the C locale nothing is left over.
  CHECK(setlocale(LC_ALL, "C"));
  CHECK(!isalpha(0xe4) && toupper(0xe4) == 0xe4);
}

int main(void) {
  c_locale();
  single_byte();
  CHECK(setlocale(LC_ALL, "en_US.UTF-8"));
  utf8_valid();
  // The _l variants take their own locale, whatever the global one is.
  CHECK(setlocale(LC_ALL, "C"));
  locale_t u = newlocale(LC_ALL_MASK, "en_US.UTF-8", 0);
  wchar_t wc;
  mbstate_t st;
  char b[8];
  memset(&st, 0, sizeof st);
  CHECK(mbrtowc_l(&wc, "\xe2\x82\xac", 3, &st, u) == 3 && wc == 0x20ac);
  memset(&st, 0, sizeof st);
  CHECK(mbrtowc_l(&wc, "\xe2\x82\xac", 3, &st, LC_C_LOCALE) == 1 && wc == 0xe2);
  CHECK(wcrtomb_l(b, 0x20ac, 0, u) == 3 && wcrtomb_l(b, 0x20ac, 0, LC_C_LOCALE) == (size_t)-1);
  CHECK(btowc_l(0xe9, u) == WEOF && btowc_l(0xe9, LC_C_LOCALE) == 0xe9);
  freelocale(u);
  puts("locale-mb ok");
  return 0;
}
