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
