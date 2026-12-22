// strftime_l, strptime_l and wcsftime of the locales. The expected file has the form of the output on macOS 26;
// the names and formats are those of the data of the emulator (locale-data.h).
// Left out, because the data lack them: %+ outside the C locale and the second set of month names (%OB); and the
// %r of ja_JP, for which macOS reads another line of its file.
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wchar.h>
#include <xlocale.h>

int main(void) {
  static const char* const names[] = {"C",           "en_US.UTF-8", "de_DE.UTF-8",     "es_ES.UTF-8",
                                      "ru_RU.UTF-8", "ja_JP.UTF-8", "fr_FR.ISO8859-1", "be_BY.CP1251"};
  static const char* const formats[] = {"%a", "%A", "%b", "%B", "%h", "%c", "%p", "%x", "%X", "%v", "%Ec", "%Ex",
                                        "%OH", "%-d %B", "%_d|%0e|%-m", "%e %b", "%r"};
  static const char* const parsed[] = {"%c", "%x", "%X", "%a %b", "%A %B"};
  static const char* const words[] = {"march", "MARCH", "mar", "\321\204\320\265\320\262", "\320\274\320\260\321\200\321\202\320\260"};
  struct tm t = {.tm_year = 120, .tm_mon = 2, .tm_mday = 5, .tm_hour = 15, .tm_min = 4, .tm_sec = 7, .tm_wday = 4,
                 .tm_yday = 64};
  char out[200];
  wchar_t w[100];
  struct tm r;

  for (unsigned i = 0; i < sizeof names / sizeof *names; i++) {
    locale_t l = newlocale(LC_ALL_MASK, names[i], 0);
    int japanese = !strncmp(names[i], "ja", 2);

    printf("== %s%s\n", names[i], l ? "" : " missing");

    if (!l)
      continue;

    for (unsigned k = 0; k < sizeof formats / sizeof *formats - japanese; k++) {
      size_t n = strftime_l(out, sizeof out, formats[k], &t, l);
      printf("%s [%s]\n", formats[k], n ? out : "");
    }

    for (unsigned k = 0; k < sizeof parsed / sizeof *parsed; k++) {
      strftime_l(out, sizeof out, parsed[k], &t, l);
      memset(&r, 0, sizeof r);
      char* e = strptime_l(out, parsed[k], &r, l);
      printf("parse %s: %s y%d m%d d%d h%d w%d\n", parsed[k], e ? (*e ? "rest" : "ok") : "null", r.tm_year, r.tm_mon,
             r.tm_mday, r.tm_hour, r.tm_wday);
    }

    for (unsigned k = 0; k < sizeof words / sizeof *words; k++) {
      memset(&r, 0, sizeof r);
      char* e = strptime_l(words[k], "%B", &r, l);
      printf("month %s: %s %d\n", words[k], e ? (*e ? e : "ok") : "null", r.tm_mon);
    }

    uselocale(l);
    size_t n = wcsftime(w, 100, L"%A|%x|%B", &t);
    n = wcstombs(out, w, sizeof out) == (size_t)-1 ? 0 : n;
    printf("wcsftime %zu [%s]\n", n, n ? out : "");
    printf("strftime [%s]\n", strftime(out, sizeof out, "%A %c", &t) ? out : "");
    uselocale(LC_GLOBAL_LOCALE);
    freelocale(l);
  }

  setlocale(LC_TIME, "C");
  printf("%s\n", strftime(out, sizeof out, "%+", &t) ? out : "");
  return 0;
}
