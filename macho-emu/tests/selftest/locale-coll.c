// strcoll and wcscoll of the locales as macOS 26 prints them (locale-coll.expected): the words of each list sorted
// with strcoll, "=" between equal ones, and the number of pairs where wcscoll has another sign.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <locale.h>
#include <wchar.h>

static const char* const words[] = {
    "", " ", "-", "_", ".", "1", "10", "9", "a", "A", "b", "B", "z", "Z", "ab", "aB", "Ab", "AB", "a b", "a-b", "abc",
    "apple", "Apple", "banana", "co-op", "coop", "resume", "r\u00e9sum\u00e9", "Resume", "cote", "cot\u00e9",
    "c\u00f4te", "c\u00f4t\u00e9", "\u00e4", "\u00c4", "\u00e5", "\u00c5", "\u00f6", "\u00d6", "\u00f8", "\u00e6",
    "ae", "af", "\u00df", "ss", "st", "\u00f1", "n", "o", "c", "ch", "Ch", "CH", "h", "i", "\u0131", "\u0130", "cs",
    "d", "dz", "dzs", "aa", "Aa", "AA", "a\u00e4", "lj", "l", "ly", "m", "nj", "s", "\u0161", "sz", "t", "v", "w",
    "y", "\u0142", "\u017e", "\u017c", "\u010d", "\u0111", "\u00f0", "\u00fe", "\u00fc", "ii", "a\u0301", "a\u0302b",
    "ab\u0301", "a\u0301b", "a\u4e00", "a\x01", "\u212a", "K", "k", "\u00aa", "\u0430", "\u0431", "\u0439", "\u0438",
    "\u0451", "\u045e", "\u0456", "\u0457", "\u044f", "\u03b1", "\u03ac", "\u0391", "\u03c9", "\u05d0", "\u05d1",
    "\u05d0\u05a9", "\u0627", "\u0623", "\ufe83", "\u0628", "\ufe8f", "\u064b", "\ufe70", "\u1200", "\u1372",
    "\u0561", "\u0915", "\u0902", "\u4e00", "\u4e01", "d\u017e", "d\u0302\u017e", "ll", "cz"};
enum { NWORDS = sizeof words / sizeof words[0] };

// words of a single-byte code set, as bytes of ISO 8859-1
static const char* const bytes[] = {"a", "A", "b", "z", "\xe4", "\xc4", "\xe6", "\xdf", "ss", "\xf1", "n", "o",
                                    "\xf6", "\xa7", "\xb7", "-", " ", "1", "a-b", "ab", "c", "ch",
                                    "CH", "cz", "ll", "lm",
                                    "c\xf4te", "cot\xe9"};
enum { NBYTES = sizeof bytes / sizeof bytes[0] };

static int cmp(const void* a, const void* b) {
  const char* x = *(const char* const*)a;
  const char* y = *(const char* const*)b;
  int r = strcoll(x, y);

  return r ? r : strcmp(x, y);
}

static void run(const char* locale, const char* const* list, int n, int wide) {
  const char* s[NWORDS];
  int differ = 0;

  if (!setlocale(LC_ALL, locale)) {
    printf("%s: no such locale\n", locale);
    return;
  }
  memcpy(s, list, n * sizeof s[0]);
  qsort(s, n, sizeof s[0], cmp);
  printf("%s:", locale);
  for (int i = 0; i < n; i++)
    printf("%s[%s]", i && !strcoll(s[i - 1], s[i]) ? "=" : " ", s[i]);
  for (int i = 0; wide && i < n; i++)
    for (int j = 0; j < n; j++) {
      wchar_t a[32], b[32];
      mbstowcs(a, s[i], 32);
      mbstowcs(b, s[j], 32);
      int x = wcscoll(a, b), y = strcoll(s[i], s[j]);
      differ += (x > 0) - (x < 0) != (y > 0) - (y < 0);
    }
  printf("\nwcscoll differs %d\n", differ);
}

int main(void) {
  static const char* const locales[] = {
      "C",           "POSIX",       "C.UTF-8",     "en_US.UTF-8", "de_DE",       "fr_CA.UTF-8", "sv_SE.UTF-8",
      "fi_FI.UTF-8", "da_DK.UTF-8", "nb_NO.UTF-8", "no_NO.UTF-8", "is_IS.UTF-8", "es_ES.UTF-8", "et_EE.UTF-8",
      "lt_LT.UTF-8", "lv_LV.UTF-8", "pl_PL.UTF-8", "cs_CZ.UTF-8", "sk_SK.UTF-8", "sl_SI.UTF-8", "hr_HR.UTF-8",
      "sr_RS.UTF-8", "sr_RS.UTF-8@latin", "hu_HU.UTF-8", "ro_RO.UTF-8", "tr_TR.UTF-8", "se_NO.UTF-8",
      "ru_RU.UTF-8", "uk_UA.UTF-8", "be_BY.UTF-8", "bg_BG.UTF-8", "kk_KZ.UTF-8", "el_GR.UTF-8", "he_IL.UTF-8",
      "ar_AE.UTF-8", "fa_IR.UTF-8", "fa_AF.UTF-8", "am_ET.UTF-8", "hy_AM.UTF-8", "hi_IN.UTF-8", "af_ZA.UTF-8",
      "ca_ES.UTF-8", "ja_JP.UTF-8", "zh_CN.UTF-8", "ko_KR.UTF-8"};
  static const char* const sb[] = {"en_US.ISO8859-1", "de_DE.ISO8859-1", "sv_SE.ISO8859-1", "es_ES.ISO8859-1",
                                   "da_DK.ISO8859-1", "is_IS.ISO8859-1", "en_US.ISO8859-15", "en_US.US-ASCII",
                                   "ca_ES.ISO8859-1", "fr_CA.ISO8859-1"};

  for (size_t i = 0; i < sizeof locales / sizeof locales[0]; i++) {
    // the CJK locales: macOS sorts the ideographs and syllables by its own tables, only the letters are the same
    int cjk = strstr(locales[i], "_JP") || strstr(locales[i], "_CN") || strstr(locales[i], "_KR");

    run(locales[i], words, cjk ? 27 : NWORDS, i >= 2);
  }
  for (size_t i = 0; i < sizeof sb / sizeof sb[0]; i++)
    run(sb[i], bytes, i == 7 ? 4 : NBYTES, 0);
  return 0;
}
