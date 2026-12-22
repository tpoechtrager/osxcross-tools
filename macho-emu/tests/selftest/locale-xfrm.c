// strxfrm and wcsxfrm sort like strcoll. macOS 26 does not do that itself: its strxfrm keeps fewer levels than
// strcoll compares.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <locale.h>
#include <wchar.h>

static const char* const words[] = {
    "", " ", "-", "_", "1", "10", "a", "A", "b", "B", "ab", "aB", "Ab", "AB", "a b", "a-b", "resume",
    "r\u00e9sum\u00e9",
    "Resume", "cote", "cot\u00e9", "c\u00f4te", "\u00e4", "\u00c4", "\u00e6", "ae", "\u00df", "ss", "ch", "Ch", "h",
    "cs", "dz", "dzs", "aa", "Aa", "a\u00e4", "lj", "nj", "z", "a\u0301", "a\u0301b", "ab\u0301", "a\u4e00",
    "a\u4e01", "a\u0302b", "a\x01", "\u212a", "K", "k", "\u0430", "\u0451", "\u03b1", "\u03ac", "\u0627", "\u064b",
    "\u1200", "\u4e00"};
enum { NWORDS = sizeof words / sizeof words[0] };

static int sign(int x) {
  return (x > 0) - (x < 0);
}

static void run(const char* locale) {
  static char x[NWORDS][512];
  static wchar_t w[NWORDS][32], wx[NWORDS][512];
  int narrow = 0, wide = 0;

  if (!setlocale(LC_ALL, locale)) {
    printf("%s: no such locale\n", locale);
    return;
  }
  for (int i = 0; i < NWORDS; i++) {
    size_t n = strxfrm(x[i], words[i], sizeof x[i]);

    mbstowcs(w[i], words[i], 32);
    if (n >= sizeof x[i] || n != strlen(x[i]) || strxfrm(NULL, words[i], 0) != n)
      printf("%s: strxfrm length of word %d\n", locale, i);
    n = wcsxfrm(wx[i], w[i], 512);
    if (n >= 512 || n != wcslen(wx[i]) || wcsxfrm(NULL, w[i], 0) != n)
      printf("%s: wcsxfrm length of word %d\n", locale, i);
  }
  for (int i = 0; i < NWORDS; i++)
    for (int j = 0; j < NWORDS; j++) {
      narrow += sign(strcmp(x[i], x[j])) != sign(strcoll(words[i], words[j]));
      wide += sign(wcscmp(wx[i], wx[j])) != sign(wcscoll(w[i], w[j]));
    }
  printf("%s: %d %d\n", locale, narrow, wide);
}

int main(void) {
  static const char* const locales[] = {"C",           "en_US.UTF-8", "de_DE",       "da_DK.UTF-8",
                                        "cs_CZ.UTF-8", "hu_HU.UTF-8", "ru_RU.UTF-8", "el_GR.UTF-8",
                                        "ar_AE.UTF-8", "am_ET.UTF-8", "fr_CA.UTF-8", "ja_JP.UTF-8"};

  for (size_t i = 0; i < sizeof locales / sizeof locales[0]; i++)
    run(locales[i]);
  return 0;
}
