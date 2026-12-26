/* Locales: the environment variables, collation and the number format. */
//--- locale-env.c
// setlocale(LC_ALL, "") reads LC_ALL, then LC_<category>, then LANG. MODE selects the case, the environment
// comes from --env. Exit code 0 when all checks pass, else 1.
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(c)                                          \
  do {                                                    \
    if (!(c)) {                                           \
      fprintf(stderr, "locale-env: line %d: %s\n", __LINE__, #c); \
      exit(1);                                            \
    }                                                     \
  } while (0)

int main(void) {
  const char* mode = getenv("MODE");

  CHECK(mode);
  if (!strcmp(mode, "lang")) { // LANG=en_US.UTF-8, LC_CTYPE=C
    CHECK(!strcmp(setlocale(LC_ALL, ""), "en_US.UTF-8/C/en_US.UTF-8/en_US.UTF-8/en_US.UTF-8/en_US.UTF-8"));
    CHECK(MB_CUR_MAX == 1);
  } else if (!strcmp(mode, "all")) { // LC_ALL=C.UTF-8, LANG=de_DE.UTF-8, LC_CTYPE=C
    CHECK(!strcmp(setlocale(LC_ALL, ""), "C.UTF-8"));
    CHECK(MB_CUR_MAX == 4);
  } else if (!strcmp(mode, "bad")) { // LANG=xx_YY.ISO8859-1: unknown, nothing changes
    CHECK(!setlocale(LC_ALL, ""));
    CHECK(!strcmp(setlocale(LC_ALL, NULL), "C"));
    CHECK(!setlocale(LC_CTYPE, ""));
  } else if (!strcmp(mode, "empty")) { // LANG is set but empty
    CHECK(!strcmp(setlocale(LC_ALL, ""), "C"));
  } else if (!strcmp(mode, "category")) { // LANG=en_US.UTF-8: one category
    CHECK(!strcmp(setlocale(LC_CTYPE, ""), "en_US.UTF-8"));
    CHECK(!strcmp(setlocale(LC_ALL, NULL), "C/en_US.UTF-8/C/C/C/C"));
  } else {
    CHECK(0);
  }
  puts("locale-env ok");
  return 0;
}
//--- locale-mac2.c
// Probes that were run on macOS 26 (wcscmp, strcmp, the names without a code set and ISO8859-1, POSIX, byte
// collation of C.UTF-8). The expected output is locale-mac2.expected. The strcoll order of en_US.UTF-8 is in
// locale-coll.c.
#include <stdio.h>
#include <string.h>
#include <locale.h>
#include <langinfo.h>
#include <wchar.h>
#include <stdlib.h>
int main(void){
 printf("wcscmp a,c=%d c,a=%d\n",wcscmp(L"a",L"c"),wcscmp(L"c",L"a"));
 printf("strcmp a,c=%d\n",strcmp("a","c"));
 const char*n[]={"C.UTF-8","en_US","en_US.ISO8859-1","de_DE","POSIX",NULL};
 for(int i=0;n[i];i++){if(!setlocale(LC_ALL,n[i])){printf("%s NULL\n",n[i]);continue;}
  struct lconv*l=localeconv();printf("%s: CODESET=%s MB=%d dp=%s ts=[%s] fd=%d D_FMT=%s ALL=%s\n",n[i],nl_langinfo(CODESET),(int)MB_CUR_MAX,l->decimal_point,l->thousands_sep,l->frac_digits,nl_langinfo(D_FMT),setlocale(LC_ALL,NULL));}

 printf("C.UTF-8 strcoll(a,B)=%d\n",(setlocale(LC_ALL,"C.UTF-8"),strcoll("a","B")));
 return 0;}
//--- locale-mac2.expected
wcscmp a,c=-1 c,a=1
strcmp a,c=-1
C.UTF-8: CODESET=UTF-8 MB=4 dp=. ts=[] fd=127 D_FMT=%m/%d/%y ALL=C.UTF-8
en_US: CODESET= MB=4 dp=. ts=[,] fd=2 D_FMT=%m/%d/%Y ALL=en_US
en_US.ISO8859-1: CODESET=ISO8859-1 MB=1 dp=. ts=[,] fd=2 D_FMT=%m/%d/%Y ALL=en_US.ISO8859-1
de_DE: CODESET= MB=4 dp=, ts=[.] fd=2 D_FMT=%d.%m.%Y ALL=de_DE
POSIX: CODESET=US-ASCII MB=1 dp=. ts=[] fd=127 D_FMT=%m/%d/%y ALL=POSIX
C.UTF-8 strcoll(a,B)=31
//--- locale-numeric.c
// The decimal point of LC_NUMERIC in printf, strtod and sscanf. Prints the results; the expected output is
// locale-numeric.expected (printed by the same program on macOS 26).
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

static void show(const char* name) {
  char b[64], *e;
  double d = 0, x;
  float f = 0;
  int n;

  if (!setlocale(LC_ALL, name)) {
    printf("%s: no locale\n", name);
    return;
  }
  snprintf(b, sizeof b, "%.2f|%g|%e|%a|%#.0f|%10.3f", 3.14159, 2.5, 1234.5, 0.75, 7.0, -2.5);
  printf("%s: %s\n", name, b);
  x = strtod("3,25", &e);
  printf("  strtod 3,25 = %g rest [%s]\n", x, e);
  x = strtod("3.25", &e);
  printf("  strtod 3.25 = %g rest [%s]\n", x, e);
  x = strtod("0x1,8p1", &e);
  printf("  strtod 0x1,8p1 = %g rest [%s]\n", x, e);
  x = atof("1,5");
  printf("  atof 1,5 = %g\n", x);
  n = sscanf("6,5 7.5", "%lf %f", &d, &f);
  printf("  sscanf = %d %g %g\n", n, d, f);
  n = sscanf(",5", "%lf", &d);
  printf("  sscanf ,5 = %d %g\n", n, n == 1 ? d : 0.0);
}

int main(void) {
  show("C");
  show("de_DE.UTF-8");
  show("pt_BR");
  show("en_US.UTF-8");
  show("fr_FR.ISO8859-1");
  return 0;
}
//--- locale-numeric.expected
C: 3.14|2.5|1.234500e+03|0x1.8p-1|7.|    -2.500
  strtod 3,25 = 3 rest [,25]
  strtod 3.25 = 3.25 rest []
  strtod 0x1,8p1 = 1 rest [,8p1]
  atof 1,5 = 1
  sscanf = 1 6 0
  sscanf ,5 = 0 0
de_DE.UTF-8: 3,14|2,5|1,234500e+03|0x1,8p-1|7,|    -2,500
  strtod 3,25 = 3,25 rest []
  strtod 3.25 = 3 rest [.25]
  strtod 0x1,8p1 = 3 rest []
  atof 1,5 = 1,5
  sscanf = 2 6,5 7
  sscanf ,5 = 1 0,5
pt_BR: 3,14|2,5|1,234500e+03|0x1,8p-1|7,|    -2,500
  strtod 3,25 = 3,25 rest []
  strtod 3.25 = 3 rest [.25]
  strtod 0x1,8p1 = 3 rest []
  atof 1,5 = 1,5
  sscanf = 2 6,5 7
  sscanf ,5 = 1 0,5
en_US.UTF-8: 3.14|2.5|1.234500e+03|0x1.8p-1|7.|    -2.500
  strtod 3,25 = 3 rest [,25]
  strtod 3.25 = 3.25 rest []
  strtod 0x1,8p1 = 1 rest [,8p1]
  atof 1,5 = 1
  sscanf = 1 6 0
  sscanf ,5 = 0 0
fr_FR.ISO8859-1: 3,14|2,5|1,234500e+03|0x1,8p-1|7,|    -2,500
  strtod 3,25 = 3,25 rest []
  strtod 3.25 = 3 rest [.25]
  strtod 0x1,8p1 = 3 rest []
  atof 1,5 = 1,5
  sscanf = 2 6,5 7
  sscanf ,5 = 1 0,5
//--- locale-xfrm.c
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
//--- locale-xfrm.expected
C: 0 0
en_US.UTF-8: 0 0
de_DE: 0 0
da_DK.UTF-8: 0 0
cs_CZ.UTF-8: 0 0
hu_HU.UTF-8: 0 0
ru_RU.UTF-8: 0 0
el_GR.UTF-8: 0 0
ar_AE.UTF-8: 0 0
am_ET.UTF-8: 0 0
fr_CA.UTF-8: 0 0
ja_JP.UTF-8: 0 0
//--- printf-grouping.c
/* The ' flag of printf: thousands separators and grouping of the locale, with width, precision and wide output. The
   .expected file is the output on macOS 27. */
#include <limits.h>
#include <locale.h>
#include <math.h>
#include <stdio.h>
#include <wchar.h>

int main(void) {
  static const char* const locales[] = {"C", "en_US.UTF-8", "de_DE.UTF-8", "hi_IN.UTF-8", "fr_FR.UTF-8", "de_CH.UTF-8"};

  for (size_t i = 0; i < sizeof locales / sizeof *locales; i++) {
    char s[400];
    wchar_t w[400];
    int n;

    printf("== %s\n", setlocale(LC_ALL, locales[i]) ? locales[i] : "no locale");
    n = snprintf(s, sizeof s, "%'d|%'u|%'x|%'o|%'d|%'d|%'d|%'lld", 1234567, 1234567u, 1234567, 1234567, 999, -1000, 0,
                 LLONG_MIN);
    printf("%d %s\n", n, s);
    n = snprintf(s, sizeof s, "%'15d|%'-15d|%'015d|%'.12d|%'.7d", -1234567, 1234567, 1234567, 1234567, 1234567);
    printf("%d %s\n", n, s);
    n = snprintf(s, sizeof s, "%'f|%'.0f|%'020.2f|%'.3f|%'Lf|%'f", 1234567.891, 1e15, 1234567.0, 999.5, 1234567.5L, INFINITY);
    printf("%d %s\n", n, s);
    n = snprintf(s, sizeof s, "%'e|%'g|%'.10g|%'a", 1234567.0, 1234567.0, 1234567.0, 1.0);
    printf("%d %s\n", n, s);
    n = swprintf(w, 400, L"%'d|%'15d|%'.2f|%'020.2f", 1234567, 1234567, 1234567.0, 1234567.0);
    printf("%d", n);
    for (int k = 0; k < n; k++)
      printf(" %x", (unsigned)w[k]);
    printf("\n");
  }

  return 0;
}
//--- printf-grouping.expected
== C
63 1234567|1234567|12d687|4553207|999|-1000|0|-9223372036854775808
68        -1234567|1234567        |000000001234567|000001234567|1234567
79 1234567.891000|1000000000000000|00000000001234567.00|999.500|1234567.500000|inf
39 1.234567e+06|1.23457e+06|1234567|0x1p+0
55 31 32 33 34 35 36 37 7c 20 20 20 20 20 20 20 20 31 32 33 34 35 36 37 7c 31 32 33 34 35 36 37 2e 30 30 7c 30 30 30 30 30 30 30 30 30 30 31 32 33 34 35 36 37 2e 30 30
== en_US.UTF-8
76 1,234,567|1,234,567|12d687|4,553,207|999|-1,000|0|-9,223,372,036,854,775,808
70      -1,234,567|1,234,567      |0000001,234,567|0001,234,567|1,234,567
88 1,234,567.891000|1,000,000,000,000,000|000000001,234,567.00|999.500|1,234,567.500000|inf
41 1.234567e+06|1.23457e+06|1,234,567|0x1p+0
59 31 2c 32 33 34 2c 35 36 37 7c 20 20 20 20 20 20 31 2c 32 33 34 2c 35 36 37 7c 31 2c 32 33 34 2c 35 36 37 2e 30 30 7c 30 30 30 30 30 30 30 30 31 2c 32 33 34 2c 35 36 37 2e 30 30
== de_DE.UTF-8
76 1.234.567|1.234.567|12d687|4.553.207|999|-1.000|0|-9.223.372.036.854.775.808
70      -1.234.567|1.234.567      |0000001.234.567|0001.234.567|1.234.567
88 1.234.567,891000|1.000.000.000.000.000|000000001.234.567,00|999,500|1.234.567,500000|inf
41 1,234567e+06|1,23457e+06|1.234.567|0x1p+0
59 31 2e 32 33 34 2e 35 36 37 7c 20 20 20 20 20 20 31 2e 32 33 34 2e 35 36 37 7c 31 2e 32 33 34 2e 35 36 37 2c 30 30 7c 30 30 30 30 30 30 30 30 31 2e 32 33 34 2e 35 36 37 2c 30 30
== hi_IN.UTF-8
78 12,34,567|12,34,567|12d687|45,53,207|999|-1,000|0|-92,23,37,20,36,85,47,75,808
70      -12,34,567|12,34,567      |00000012,34,567|00012,34,567|12,34,567
90 12,34,567.891000|1,00,00,00,00,00,00,000|0000000012,34,567.00|999.500|12,34,567.500000|inf
41 1.234567e+06|1.23457e+06|12,34,567|0x1p+0
59 31 32 2c 33 34 2c 35 36 37 7c 20 20 20 20 20 20 31 32 2c 33 34 2c 35 36 37 7c 31 32 2c 33 34 2c 35 36 37 2e 30 30 7c 30 30 30 30 30 30 30 30 31 32 2c 33 34 2c 35 36 37 2e 30 30
== fr_FR.UTF-8
102 1 234 567|1 234 567|12d687|4 553 207|999|-1 000|0|-9 223 372 036 854 775 808
75  -1 234 567|1 234 567  |001 234 567|1 234 567|1 234 567
106 1 234 567,891000|1 000 000 000 000 000|00001 234 567,00|999,500|1 234 567,500000|inf
45 1,234567e+06|1,23457e+06|1 234 567|0x1p+0
59 31 202f 32 33 34 202f 35 36 37 7c 20 20 20 20 20 20 31 202f 32 33 34 202f 35 36 37 7c 31 202f 32 33 34 202f 35 36 37 2c 30 30 7c 30 30 30 30 30 30 30 30 31 202f 32 33 34 202f 35 36 37 2c 30 30
== de_CH.UTF-8
102 1’234’567|1’234’567|12d687|4’553’207|999|-1’000|0|-9’223’372’036’854’775’808
75  -1’234’567|1’234’567  |001’234’567|1’234’567|1’234’567
106 1’234’567.891000|1’000’000’000’000’000|00001’234’567.00|999.500|1’234’567.500000|inf
45 1.234567e+06|1.23457e+06|1’234’567|0x1p+0
59 31 2019 32 33 34 2019 35 36 37 7c 20 20 20 20 20 20 31 2019 32 33 34 2019 35 36 37 7c 31 2019 32 33 34 2019 35 36 37 2e 30 30 7c 30 30 30 30 30 30 30 30 31 2019 32 33 34 2019 35 36 37 2e 30 30
