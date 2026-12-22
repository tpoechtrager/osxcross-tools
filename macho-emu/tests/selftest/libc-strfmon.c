/* strfmon and strfmon_l in the C, en_US and de_DE locales: flags, widths, precisions, E2BIG and EINVAL. The exit
   code is the line of the first failed check. */
#include <errno.h>
#include <locale.h>
#include <monetary.h>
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
  return 0;
}
