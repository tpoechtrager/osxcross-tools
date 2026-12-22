// strtol, strtod, atoi, wcstol and div: results, end pointers and errno as macOS 26 gives them. Output is compared
// with number-parse.expected.
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static const char* opaque(const char* s) {
  const char* volatile v = s;
  return v;
}

static void tol(const char* s, int base) {
  char* e;
  long v;
  unsigned long u;
  long long q;
  unsigned long long uq;
  intmax_t im;
  int e1, e2, e3, e4, e5;
  long o1, o2, o3, o4, o5;

  errno = 0;
  v = strtol(opaque(s), &e, base);
  e1 = errno;
  o1 = e - s;
  errno = 0;
  u = strtoul(opaque(s), &e, base);
  e2 = errno;
  o2 = e - s;
  errno = 0;
  q = strtoll(opaque(s), &e, base);
  e3 = errno;
  o3 = e - s;
  errno = 0;
  uq = strtoull(opaque(s), &e, base);
  e4 = errno;
  o4 = e - s;
  errno = 0;
  im = strtoimax(opaque(s), &e, base);
  e5 = errno;
  o5 = e - s;
  printf("[%s] b%d: l=%ld/%d/%ld ul=%lu/%d/%ld ll=%lld/%d/%ld ull=%llu/%d/%ld im=%jd/%d/%ld\n", s, base, v, e1, o1, u, e2, o2, q, e3,
         o3, uq, e4, o4, (intmax_t)im, e5, o5);
}

static void tod(const char* s) {
  char* e;
  double d;
  float f;
  int e1, e2;
  long o1, o2;

  errno = 0;
  d = strtod(opaque(s), &e);
  e1 = errno;
  o1 = e - s;
  errno = 0;
  f = strtof(opaque(s), &e);
  e2 = errno;
  o2 = e - s;
  printf("[%s]: d=%a/%d/%ld f=%a/%d/%ld sign=%d%d\n", s, d, e1, o1, (double)f, e2, o2, signbit(d) != 0, (int)isnan(d));
}

int main(void) {
  static const char* const ints[] = {"0", "1", "-1", "+1", "  42", "\t\n\v\f\r 7", "42abc", "abc", "", " ", "-", "+", "0x", "0x1f", "0X1F", "0xg", "0x 1",
    "010", "08", "0b11", "9223372036854775807", "9223372036854775808", "-9223372036854775808", "-9223372036854775809",
    "18446744073709551615", "18446744073709551616", "-18446744073709551615", "4294967295", "4294967296", "2147483648",
    "-2147483649", "99999999999999999999999", "1_000", "1 2", "- 1", "+-1", "--1", "0x-1", "00x1", "\xc2\xa0" "5", "1e5", "z", "Z", "zz", "7fffffff", "ffffffffffffffff", "0000000000000000000000000000012"};
  static const int bases[] = {0, 10, 16, 8, 2, 36, 1, 37, -1};
  size_t i, j;
  static const char* const dbls[] = {"0", "-0", "+0", "1", "1.5", ".5", "5.", ".", "-.", "+.5e1", "1e", "1e+", "1e-", "1e5", "1E5", "1e+5", "1e-5", "1e400", "-1e400", "1e-400", "-1e-400",
    "4.9e-324", "2.4703282292062327e-324", "2.4703282292062328e-324", "1.7976931348623157e308", "1.7976931348623159e308", "2.2250738585072014e-308", "2.225073858507201e-308",
    "1e-45", "1.4e-45", "7e-46", "7.1e-46", "3.4028235e38", "3.4028236e38", "3.40282357e38", "1e39", "1e-46", "0x", "0x1", "0x1p", "0x1p3", "0x.8", "0x1.8p1", "0X1.8P-1", "0x1p-1075", "0x1p1024", "0x1.fffffffffffffp1023", "0xp1", "0x.p1", "0x1.p1",
    "inf", "-inf", "INF", "Inf", "infinity", "INFINITY", "infinit", "infx", "in", "nan", "NAN", "-nan", "nan(", "nan()", "nan(abc)", "nan(abc", "nan(0x1)", "nan(a b)", "nanx", "na",
    "  1.5", "\n1.5", "1.5  ", "1,5", "1.5.5", "--1", "+-1", "1e5e5", "0.1", "0.2", "0.3", "123456789012345678901234567890", "0.000000000000000000000000000001", "1" "000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000",
    "9007199254740993", "9007199254740992.5", "1.00000000000000011102230246251565404236316680908203125", "1.00000000000000011102230246251565404236316680908203126", "0.1e1", "1e0", "00001", "-00001.5e-0003",
    "1e-4940", "1e4940", "1e4932", "1e-4950", "3.6451995318824746e-4951", "3.6451995318824745e-4951", "1.18973149535723176502e4932", "1.18973149535723176503e4932"};
  const char* ws[] = {"1", "-1", "0x10", "12 34", " 56", "+7", "-8x", "2147483648", "-2147483649", "4294967296", "x", "9223372036854775808"};

  for (i = 0; i < sizeof ints / sizeof *ints; i++)
    for (j = 0; j < sizeof bases / sizeof *bases; j++)
      if (j < 3 || i % 5 == 0)
        tol(ints[i], bases[j]);
  for (i = 0; i < sizeof dbls / sizeof *dbls; i++)
    tod(dbls[i]);
  for (i = 0; i < sizeof ws / sizeof *ws; i++) {
    errno = 0;
    printf("atoi=%d atol=%ld atoll=%lld", atoi(opaque(ws[i])), atol(opaque(ws[i])), atoll(opaque(ws[i])));
    printf(" atof=%a errno=%d\n", atof(opaque(ws[i])), errno);
  }
  {
    wchar_t* we;
    wchar_t w[] = L"  -123abc";
    wchar_t wd[] = L"1.5e2x";

    errno = 0;
    printf("wcstol=%ld end=%ld wcstoul=%lu wcstod=%a end=%ld\n", wcstol(w, &we, 10), (long)(we - w), wcstoul(L"77", &we, 8), wcstod(wd, &we), (long)(we - wd));
  }
  printf("strtol(NULL end) %ld\n", strtol(opaque("12"), NULL, 10));
  printf("llabs %lld imaxabs %jd labs %ld abs %d\n", llabs(-5LL), imaxabs(-6), labs(-7L), abs(-8));
  {
    div_t d = div(-7, 2);
    ldiv_t ld = ldiv(-7L, 2L);
    lldiv_t lld = lldiv(7LL, -2LL);
    imaxdiv_t imd = imaxdiv(-7, -2);

    printf("div %d %d ldiv %ld %ld lldiv %lld %lld imaxdiv %jd %jd\n", d.quot, d.rem, ld.quot, ld.rem, lld.quot, lld.rem, imd.quot, imd.rem);
  }
  return 0;
}
