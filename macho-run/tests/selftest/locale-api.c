// Locales (libc/locale/locale.c): setlocale and its names, locale objects, per-thread locales, localeconv and
// nl_langinfo. The expected values are Darwin's. Exit code 0 when all checks pass, else 1 (the line of the
// failed check is on stderr).
#include <langinfo.h>
#include <locale.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>
#include <xlocale.h>

#ifndef LC_C_LOCALE // SDKs before iOS 12
#define LC_C_LOCALE ((locale_t)0)
#endif

#define CHECK(c)                                          \
  do {                                                    \
    if (!(c)) {                                           \
      fprintf(stderr, "locale-api: line %d: %s\n", __LINE__, #c); \
      exit(1);                                            \
    }                                                     \
  } while (0)

static int other_thread_max;

static void* other_thread(void* arg) {
  // The main thread has called uselocale with a UTF-8 locale: this thread still has the global one.
  other_thread_max = MB_CUR_MAX;
  CHECK(!iswalpha(0xe9));
  CHECK(uselocale(0) == LC_GLOBAL_LOCALE);
  locale_t l = newlocale(LC_CTYPE_MASK, "de_DE.UTF-8", 0);
  CHECK(l);
  uselocale(l);
  CHECK(iswalpha(0xe9) && MB_CUR_MAX == 4);
  uselocale(LC_GLOBAL_LOCALE);
  freelocale(l);
  return arg;
}

int main(void) {
  // The start: the C locale everywhere (the environment of the guest is empty).
  CHECK(!strcmp(setlocale(LC_ALL, NULL), "C"));
  CHECK(!strcmp(setlocale(LC_CTYPE, NULL), "C"));
  CHECK(!strcmp(setlocale(LC_ALL, ""), "C"));
  CHECK(MB_CUR_MAX == 1);
  CHECK(!strcmp(nl_langinfo(CODESET), "US-ASCII"));
  CHECK(!strcmp(setlocale(LC_ALL, "POSIX"), "POSIX"));
  CHECK(!strcmp(nl_langinfo(CODESET), "US-ASCII") && !strcmp(setlocale(LC_ALL, "C"), "C"));

  // Unknown names fail and change nothing.
  CHECK(!setlocale(LC_ALL, "nonsense"));
  CHECK(!setlocale(LC_ALL, "fr_FR.ISO8859-3"));
  CHECK(!setlocale(LC_CTYPE, "en_US.utf8"));
  CHECK(!setlocale(LC_CTYPE, "xx.UTF-8"));
  CHECK(!setlocale(LC_ALL, "xx_YY.UTF-8"));        // the names are those of the macOS locale directory
  CHECK(!setlocale(LC_ALL, "C.utf8"));
  CHECK(!setlocale(LC_ALL, "en_US.UTF-8@euro"));
  CHECK(!setlocale(LC_ALL, "UTF-8"));              // that directory has LC_CTYPE only
  CHECK(!setlocale(LC_NUMERIC, "UTF-8"));
  CHECK(setlocale(LC_CTYPE, "UTF-8") && MB_CUR_MAX == 4 && !strcmp(nl_langinfo(CODESET), "UTF-8"));
  CHECK(!strcmp(setlocale(LC_ALL, NULL), "C/UTF-8/C/C/C/C"));
  CHECK(setlocale(LC_CTYPE, "C"));
  CHECK(!setlocale(LC_ALL, "en_US.UTF-8/C"));
  CHECK(!setlocale(99, "C"));
  CHECK(!strcmp(setlocale(LC_ALL, NULL), "C"));

  // One category: the others keep their name, and the query of LC_ALL lists them as
  // collate/ctype/monetary/numeric/time/messages.
  CHECK(!strcmp(setlocale(LC_CTYPE, "en_US.UTF-8"), "en_US.UTF-8"));
  CHECK(!strcmp(setlocale(LC_CTYPE, NULL), "en_US.UTF-8"));
  CHECK(!strcmp(setlocale(LC_NUMERIC, NULL), "C"));
  CHECK(!strcmp(setlocale(LC_ALL, NULL), "C/en_US.UTF-8/C/C/C/C"));
  CHECK(MB_CUR_MAX == 4);
  CHECK(!strcmp(nl_langinfo(CODESET), "UTF-8"));
  CHECK(setlocale(LC_ALL, "C/C/C/C/C/de_DE.UTF-8"));
  CHECK(!strcmp(setlocale(LC_ALL, NULL), "C/C/C/C/C/de_DE.UTF-8"));
  CHECK(!strcmp(setlocale(LC_MESSAGES, NULL), "de_DE.UTF-8"));
  CHECK(MB_CUR_MAX == 1);
  CHECK(!strcmp(setlocale(LC_ALL, "C.UTF-8"), "C.UTF-8"));
  CHECK(MB_CUR_MAX == 4);
  CHECK(!strcmp(setlocale(LC_ALL, "C"), "C"));
  CHECK(MB_CUR_MAX == 1);

  // The numeric and monetary data of the English locales and the C locale.
  struct lconv* lc = localeconv();
  CHECK(!strcmp(lc->decimal_point, ".") && !strcmp(lc->thousands_sep, "") && !strcmp(lc->grouping, ""));
  CHECK(lc->frac_digits == 127 && lc->p_cs_precedes == 127 && lc->int_n_sign_posn == 127);
  CHECK(!strcmp(nl_langinfo(RADIXCHAR), ".") && !strcmp(nl_langinfo(THOUSEP), ""));
  CHECK(!strcmp(nl_langinfo(YESEXPR), "^[yY]") && !strcmp(nl_langinfo(NOEXPR), "^[nN]"));
  CHECK(!strcmp(nl_langinfo(D_T_FMT), "%a %b %e %H:%M:%S %Y") && !strcmp(nl_langinfo(D_FMT), "%m/%d/%y"));
  CHECK(!strcmp(nl_langinfo(T_FMT), "%H:%M:%S") && !strcmp(nl_langinfo(T_FMT_AMPM), "%I:%M:%S %p"));
  CHECK(!strcmp(nl_langinfo(AM_STR), "AM") && !strcmp(nl_langinfo(PM_STR), "PM"));
  CHECK(!strcmp(nl_langinfo(DAY_1), "Sunday") && !strcmp(nl_langinfo(ABDAY_7), "Sat"));
  CHECK(!strcmp(nl_langinfo(MON_12), "December") && !strcmp(nl_langinfo(ABMON_5), "May"));
  CHECK(!strcmp(nl_langinfo(ERA), "") && !strcmp(nl_langinfo(CRNCYSTR), ""));
  CHECK(!strcmp(nl_langinfo(9999), ""));
  CHECK(setlocale(LC_ALL, "en_US.UTF-8"));
  lc = localeconv();
  CHECK(!strcmp(lc->decimal_point, ".") && !strcmp(lc->thousands_sep, ",") && !strcmp(lc->grouping, "\3"));
  CHECK(!strcmp(lc->int_curr_symbol, "USD ") && !strcmp(lc->currency_symbol, "$"));
  CHECK(!strcmp(lc->mon_thousands_sep, ",") && !strcmp(lc->negative_sign, "-") && !strcmp(lc->positive_sign, ""));
  CHECK(lc->frac_digits == 2 && lc->int_frac_digits == 2 && lc->p_cs_precedes == 1 && lc->n_sign_posn == 1);
  CHECK(lc->p_sep_by_space == 0 && lc->p_sign_posn == 1 && lc->int_p_sep_by_space == 0 && lc->int_n_sign_posn == 1);
  CHECK(!strcmp(nl_langinfo(THOUSEP), ",") && !strcmp(nl_langinfo(D_T_FMT), "%a %b %e %X %Y"));
  CHECK(!strcmp(nl_langinfo(D_FMT), "%m/%d/%Y") && !strcmp(nl_langinfo(CRNCYSTR), "-$"));
  CHECK(!strcmp(nl_langinfo(YESEXPR), "^(([yY]([eE][sS])?)|([yY]))"));
  CHECK(!strcmp(nl_langinfo(NOEXPR), "^(([nN]([oO])?)|([nN]))"));
  CHECK(setlocale(LC_ALL, "de_DE.UTF-8"));
  lc = localeconv();
  CHECK(!strcmp(lc->decimal_point, ",") && !strcmp(lc->thousands_sep, ".") && !strcmp(lc->currency_symbol, "\xe2\x82\xac"));
  CHECK(lc->p_cs_precedes == 0 && lc->p_sep_by_space == 1 && lc->int_p_cs_precedes == 0);
  CHECK(!strcmp(nl_langinfo(D_FMT), "%d.%m.%Y") && !strcmp(nl_langinfo(DAY_1), "Sonntag"));
  CHECK(!strcmp(nl_langinfo(MON_3), "M\xc3\xa4rz") && !strcmp(nl_langinfo(ABMON_12), "Dez."));
  CHECK(!strcmp(nl_langinfo(AM_STR), "") && !strcmp(nl_langinfo(D_MD_ORDER), "dm"));
  CHECK(!strcmp(nl_langinfo(CRNCYSTR), "+\xe2\x82\xac"));
  CHECK(!strcmp(nl_langinfo(YESEXPR), "^(([jJ]([aA])?)|([jJ])|([yY]([eE][sS])?)|([yY]))"));
  // A name without a code set has UTF-8 characters and the empty code set; the others have the code set of
  // their name, and ISO8859-1 and the like are single-byte.
  CHECK(setlocale(LC_ALL, "en_US") && !strcmp(nl_langinfo(CODESET), "") && MB_CUR_MAX == 4);
  CHECK(setlocale(LC_ALL, "fr_FR.ISO8859-15") && !strcmp(nl_langinfo(CODESET), "ISO8859-15") && MB_CUR_MAX == 1);
  CHECK(!strcmp(nl_langinfo(D_FMT), "%d.%m.%Y")); // from the ISO8859-15 file
  CHECK(setlocale(LC_ALL, "ja_JP.SJIS") && !strcmp(nl_langinfo(CODESET), "SJIS")); // valid, characters are bytes
  CHECK(setlocale(LC_ALL, "C"));

  // Locale objects.
  CHECK(uselocale(0) == LC_GLOBAL_LOCALE);
  CHECK(!newlocale(LC_ALL_MASK, "nonsense", 0));
  CHECK(!newlocale(LC_ALL_MASK, NULL, 0));
  CHECK(!newlocale(1 << 7, "C", 0));
  locale_t u = newlocale(LC_CTYPE_MASK, "en_US.UTF-8", 0);
  CHECK(u && u != LC_GLOBAL_LOCALE);
  CHECK(MB_CUR_MAX_L(u) == 4 && MB_CUR_MAX_L(LC_C_LOCALE) == 1 && MB_CUR_MAX_L(LC_GLOBAL_LOCALE) == 1);
  CHECK(iswalpha_l(0xe9, u) && !iswalpha_l(0xe9, LC_C_LOCALE) && !iswalpha(0xe9));
  CHECK(towupper_l(0xe9, u) == 0xc9 && towupper_l(0xe9, LC_C_LOCALE) == 0xe9);
  CHECK(!strcmp(nl_langinfo_l(CODESET, u), "UTF-8") && !strcmp(nl_langinfo_l(CODESET, LC_C_LOCALE), "US-ASCII"));
  CHECK(!strcmp(querylocale(LC_CTYPE_MASK, u), "en_US.UTF-8"));
  CHECK(!strcmp(querylocale(LC_NUMERIC_MASK, u), "C"));
  // Another category on top of an existing locale changes that locale in place.
  locale_t v = newlocale(LC_NUMERIC_MASK, "en_US.UTF-8", u);
  CHECK(v == u && !strcmp(querylocale(LC_NUMERIC_MASK, u), "en_US.UTF-8"));
  CHECK(!strcmp(localeconv_l(u)->thousands_sep, ","));
  CHECK(!strcmp(localeconv_l(LC_C_LOCALE)->thousands_sep, ""));
  // Every locale has its own results, so a call for another one does not change them.
  locale_t en = newlocale(LC_ALL_MASK, "en_US.UTF-8", 0), de = newlocale(LC_ALL_MASK, "de_DE.UTF-8", 0);
  struct lconv* len = localeconv_l(en);
  char* cen = nl_langinfo_l(CRNCYSTR, en);
  struct lconv* lde = localeconv_l(de);
  char* cde = nl_langinfo_l(CRNCYSTR, de);
  CHECK(!strcmp(len->decimal_point, ".") && !strcmp(lde->decimal_point, ","));
  CHECK(!strcmp(cen, "-$") && !strcmp(cde, "+\xe2\x82\xac"));
  freelocale(en);
  freelocale(de);
  locale_t d = duplocale(u);
  CHECK(d && d != u && !strcmp(querylocale(LC_CTYPE_MASK, d), "en_US.UTF-8"));
  freelocale(d);
  // A failed newlocale leaves the base alone.
  CHECK(!newlocale(LC_CTYPE_MASK, "nonsense", u) && !strcmp(querylocale(LC_CTYPE_MASK, u), "en_US.UTF-8"));

  // uselocale: for the calling thread only, and the global functions follow it.
  CHECK(uselocale(u) == LC_GLOBAL_LOCALE);
  CHECK(uselocale(0) == u);
  CHECK(MB_CUR_MAX == 4 && iswalpha(0xe9) && towupper(0xe9) == 0xc9 && wcwidth(0x4e00) == 2);
  CHECK(!strcmp(nl_langinfo(CODESET), "UTF-8") && !strcmp(setlocale(LC_ALL, NULL), "C"));
  pthread_t t;
  CHECK(!pthread_create(&t, 0, other_thread, 0));
  CHECK(!pthread_join(t, 0));
  CHECK(other_thread_max == 1);
  CHECK(MB_CUR_MAX == 4 && iswalpha(0xe9));
  CHECK(uselocale(LC_GLOBAL_LOCALE) == u);
  CHECK(MB_CUR_MAX == 1 && !iswalpha(0xe9));
  freelocale(u);
  CHECK(freelocale(0) == 0);
  puts("locale-api ok");
  return 0;
}
