/* strfmon and strfmon_l in the C, en_US and de_DE locales: flags, widths, precisions, E2BIG and EINVAL; then more
   values, locales, buffer sizes and bad formats, compared with macOS 26 (libc-strfmon.expected). The exit code is
   the line of the first failed check. */
#include <errno.h>
#include <locale.h>
#include <math.h>
#include <monetary.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <xlocale.h>

static void is(int line, const char* format, double v, const char* want) {
  char b[64];
  ssize_t n = strfmon(b, sizeof b, format, v);

  if (n != (ssize_t)strlen(want) || strcmp(b, want))
    exit(line % 100 + 1);
}

#define IS(f, v, w) is(__LINE__, f, v, w)
#define CHECK(c)           \
  do {                     \
    if (!(c))              \
      exit(__LINE__ % 100 + 1); \
  } while (0)

static void edges(void) {
  /* The separators of several bytes of de_CH, fr_FR and sv_SE are cut to their first byte, as on macOS. */
  const char* loc[] = {"C", "en_US.UTF-8", "en_GB.UTF-8", "de_DE.UTF-8", "de_CH.UTF-8", "fr_FR.UTF-8", "ja_JP.UTF-8",
                       "sv_SE.UTF-8"};
  const char* fmt[] = {"%n", "%i", "%(n", "%!n", "%^!(i", "%14n", "%-14n|", "%=*#8n", "%=0#8.3n", "%#2n", "%.0n",
                       "%.4i", "%-(#8.0i|", "%%[%n]"};
  double v[] = {0.0, -0.0, 1.0, -1.0, 1234567.891, -1234567.891, -0.004, 0.005, 1e15, INFINITY, -INFINITY, NAN};

  for (unsigned l = 0; l < sizeof loc / sizeof *loc; l++) {
    CHECK(setlocale(LC_ALL, loc[l]));

    for (unsigned f = 0; f < sizeof fmt / sizeof *fmt; f++) {
      printf("%s %s:", loc[l], fmt[f]);

      for (unsigned i = 0; i < sizeof v / sizeof *v; i++) {
        /* macOS crashes for some infinities and NaNs with a left precision or four digits. */
        if (!isfinite(v[i]) && (strchr(fmt[f], '#') || strstr(fmt[f], ".4")))
          continue;

        char b[128];
        errno = 0;
        ssize_t n = strfmon(b, sizeof b, fmt[f], v[i]);

        if (n < 0)
          printf(" E%d", errno);
        else
          printf(" <%s>%zd", b, n);
      }
      printf("\n");
    }
  }

  CHECK(setlocale(LC_ALL, "en_US.UTF-8"));
  const char* sf[] = {"%n", "%20n", "%-20n", "ab%ncd", "%%", "abc", "", "%=*#5n %i"};

  for (unsigned f = 0; f < 8; f++)
    for (int size = 0; size <= 24; size++) {
      char b[64];
      errno = 0;
      ssize_t n = strfmon(b, size, sf[f], -12.5, 3.0);

      if (n >= 0)
        printf("size %u %d: %zd [%.40s]\n", f, size, n, b);
      else
        printf("size %u %d: %zd errno %d\n", f, size, n, errno);
    }

  const char* bad[] = {"%q", "%", "%5", "%=", "%#n", "%.n", "%(+n", "%+(n", "%-#-n", "%99999999999n",
                       "%.99999999999n", "%L", "%hn"};

  for (unsigned f = 0; f < sizeof bad / sizeof *bad; f++) {
    char b[256];
    errno = 0;
    ssize_t n = strfmon(b, sizeof b, bad[f], 1.5);

    if (n >= 0)
      printf("bad %s: %zd [%s]\n", bad[f], n, b);
    else
      printf("bad %s: %zd errno %d\n", bad[f], n, errno);
  }
}

int main(void) {
  IS("%n", 123.45, "123.45");
  IS("%n", -123.45, "(123.45)");
  IS("%=*#5n", 123.45, " **123.45 ");
  IS("%=0#5n", -123.45, "(00123.45)");
  IS("%14#5.4n", -123.45, "  (  123.4500)");
  IS("%-14#5.4n", 3456.781, "  3456.7810   ");
  IS("%^#5.0n", 3456.781, "  3457 ");
  IS("a %% %11n|", 123.45, "a %      123.45|");

  CHECK(setlocale(LC_ALL, "en_US.UTF-8"));
  IS("%n", -3456.781, "-$3,456.78");
  IS("%i", 3456.781, "USD3,456.78");
  IS("%(#5n", -123.45, "($   123.45)");
  IS("%!(#5n", 123.45, "    123.45 ");
  IS("%^#5n", -123.45, "-$  123.45");

  CHECK(setlocale(LC_ALL, "de_DE.UTF-8"));
  IS("%n", -3456.781, "-3.456,78 \xe2\x82\xac");
  IS("%i", 123.45, "123,45 EUR");

  CHECK(setlocale(LC_ALL, "C"));
  locale_t de = newlocale(LC_ALL_MASK, "de_DE.UTF-8", (locale_t)0);
  char b[64];
  CHECK(de && strfmon_l(b, sizeof b, de, "%n/%i", 1234.5, -1.0) > 0);
  CHECK(!strcmp(b, "1.234,50 \xe2\x82\xac/-1,00 EUR"));
  freelocale(de);

  errno = 0;
  CHECK(strfmon(b, 4, "%n", 123.45) == -1 && errno == E2BIG);
  errno = 0;
  CHECK(strfmon(b, sizeof b, "%q", 1.0) == -1 && errno == EINVAL);
  edges();
  return 0;
}
