/* wcscasecmp and friends, wcpcpy, wcpncpy, wcstoimax, a64l, l64a, ecvt, fcvt, gcvt and the ctype functions that
   <ctype.h> inlines, then the digits and formats of many values, compared with macOS 26 (libc-wchar-digits.expected).
   The exit code is the line of the first failed check. */
#include <float.h>
#include <inttypes.h>
#include <locale.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <xlocale.h>

/* Not declared by the SDK of iOS 4.2. */
int wcscasecmp(const wchar_t*, const wchar_t*);
int wcsncasecmp(const wchar_t*, const wchar_t*, size_t);
int wcscasecmp_l(const wchar_t*, const wchar_t*, locale_t);
int wcsncasecmp_l(const wchar_t*, const wchar_t*, size_t, locale_t);
wchar_t* wcpcpy(wchar_t*, const wchar_t*);
wchar_t* wcpncpy(wchar_t*, const wchar_t*, size_t);

#define CHECK(c)           \
  do {                     \
    if (!(c))              \
      exit(__LINE__ % 100 + 1); \
  } while (0)

/* The functions behind the inline ones of <ctype.h>. */
int call_digittoint(int) __asm("_digittoint");
int call_isascii(int) __asm("_isascii");
int call_toascii(int) __asm("_toascii");

static int digits(char* got, const char* want, int decpt, int want_decpt, int sign, int want_sign) {
  return !strcmp(got, want) && decpt == want_decpt && !sign == !want_sign;
}

static void conversions(void) {
  double v[] = {0.0, -0.0, INFINITY, -INFINITY, NAN, -NAN, 1.0, -1.5, 9.995, 0.0005, 0.5, 2.5, 123456.0, 1e21, 1e300,
                DBL_MAX, DBL_MIN, 4.9406564584124654e-324};
  int nd[] = {-30, -5, -2, -1, 0, 1, 2, 3, 6, 17};

  for (unsigned i = 0; i < sizeof v / sizeof *v; i++)
    for (unsigned j = 0; j < sizeof nd / sizeof *nd; j++) {
      int d, s;
      char* r = ecvt(v[i], nd[j], &d, &s);
      printf("e %u %d: [%.60s] %zu %d %d\n", i, nd[j], r, strlen(r), d, s != 0);
      r = fcvt(v[i], nd[j], &d, &s);
      printf("f %u %d: [%.60s] %zu %d %d\n", i, nd[j], r, strlen(r), d, s != 0);

      /* macOS writes garbage for infinity and NaN with a negative count. */
      if (nd[j] >= 0 || (nd[j] == -1 && isfinite(v[i]))) {
        char b[1200];
        printf("g %u %d: [%s]\n", i, nd[j], gcvt(v[i], nd[j], b));
      }
    }

  double g[] = {0.1, 0.01, 0.00012345, 0.0012345, 10, 100, 1000, 100000, 1234.5678, 99.99, -100, -0.001, 1e100, 1e-100};

  for (unsigned i = 0; i < sizeof g / sizeof *g; i++)
    for (int n = 1; n <= 6; n++) {
      char b[64];
      printf("g %g %d: [%s]\n", g[i], n, gcvt(g[i], n, b));
    }

  setlocale(LC_ALL, "de_DE.UTF-8");
  char b[64], c[64];
  printf("de [%s] [%s]\n", gcvt(1234.5, 6, b), gcvt(1e20, 1, c));
  setlocale(LC_ALL, "C");
}

int main(void) {
  CHECK(wcscasecmp(L"HeLLo", L"hello") == 0);
  CHECK(wcscasecmp(L"abc", L"ABD") < 0 && wcscasecmp(L"b", L"A") > 0 && wcscasecmp(L"ab", L"a") > 0);
  CHECK(wcsncasecmp(L"ABCx", L"abcy", 3) == 0 && wcsncasecmp(L"ABCx", L"abcy", 4) < 0);
  CHECK(wcsncasecmp(L"a", L"b", 0) == 0);
  locale_t c = newlocale(LC_ALL_MASK, "C", (locale_t)0);
  CHECK(c && wcscasecmp_l(L"Q", L"q", c) == 0 && wcsncasecmp_l(L"Q1", L"q2", 1, c) == 0);
  freelocale(c);

  wchar_t w[8];
  CHECK(wcpcpy(w, L"abc") == w + 3 && !wcscmp(w, L"abc"));
  wmemset(w, L'x', 8);
  CHECK(wcpncpy(w, L"ab", 5) == w + 2 && !w[2] && !w[4] && w[5] == L'x');
  wmemset(w, L'x', 8);
  CHECK(wcpncpy(w, L"abcdef", 3) == w + 3 && w[2] == L'c' && w[3] == L'x');

  wchar_t* end;
  CHECK(wcstoimax(L"-9223372036854775807x", &end, 10) == -INT64_C(9223372036854775807) && *end == L'x');
  CHECK(wcstoumax(L"0xffffffffffffffff", NULL, 0) == UINT64_C(0xffffffffffffffff));

  CHECK(!strcmp(l64a(0), ""));
  CHECK(!strcmp(l64a(1), "/") && !strcmp(l64a(64), "./") && !strcmp(l64a(12345678), "C34j"));
  CHECK(a64l("C34j") == 12345678 && a64l("") == 0 && a64l("./") == 64);
  CHECK(a64l(l64a(-1)) == -1);

  int d, s;
  char* r;
  r = ecvt(3.14159265, 4, &d, &s);
  CHECK(digits(r, "3142", d, 1, s, 0));
  r = ecvt(-12345.0, 3, &d, &s);
  CHECK(digits(r, "123", d, 5, s, 1));
  r = ecvt(9.999, 2, &d, &s);
  CHECK(digits(r, "10", d, 2, s, 0));
  r = ecvt(0.0, 3, &d, &s);
  CHECK(digits(r, "000", d, 1, s, 0));
  r = fcvt(3.14159265, 3, &d, &s);
  CHECK(digits(r, "3142", d, 1, s, 0));
  r = fcvt(-0.001234, 5, &d, &s);
  CHECK(digits(r, "123", d, -2, s, 1));
  r = fcvt(1234.5678, 2, &d, &s);
  CHECK(digits(r, "123457", d, 4, s, 0));
  r = fcvt(12345.0, -2, &d, &s);
  CHECK(digits(r, "1230000", d, 5, s, 0));
  r = fcvt(0.0001, 2, &d, &s);
  CHECK(digits(r, "", d, -2, s, 0));
  r = fcvt(0.0, 2, &d, &s);
  CHECK(digits(r, "00", d, 0, s, 0));

  char b[64];
  CHECK(gcvt(1234.5678, 6, b) == b && !strcmp(b, "1234.57"));
  CHECK(!strcmp(gcvt(1e20, 3, b), "1.e+20"));

  CHECK(call_digittoint('7') == 7 && call_digittoint('a') == 10 && call_digittoint('F') == 15);
  CHECK(call_digittoint('g') == 0);
  CHECK(call_isascii(127) && !call_isascii(128) && !call_isascii(-1));
  CHECK(call_toascii(0xc1) == 'A');
  conversions();
  return 0;
}
