// printf, scanf, strtod and strtol against known results. The expected texts of fmt-table.h and fmt-strto-table.h
// come from the host's glibc; the program also builds and passes on a glibc host (cc -O1 fmt.c -lm). Where Darwin
// differs from glibc, the check is under __APPLE__.
#include <errno.h>
#include <inttypes.h>
#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wchar.h>

static int fails, checks;

#define CHECK(cond)                                                       \
  do {                                                                    \
    checks++;                                                             \
    if (!(cond)) {                                                        \
      fails++;                                                            \
      if (fails < 40)                                                     \
        printf("FAIL line %d: %s\n", __LINE__, #cond);                    \
    }                                                                     \
  } while (0)

static void check_str(int line, const char* what, const char* got, const char* want) {
  checks++;
  if (strcmp(got, want)) {
    fails++;
    if (fails < 40)
      printf("FAIL line %d: %s: got [%s], want [%s]\n", line, what, got, want);
  }
}

#define SP(fmt, want, ...)                           \
  do {                                               \
    char b_[600];                                    \
    snprintf(b_, sizeof b_, fmt, __VA_ARGS__);       \
    check_str(__LINE__, fmt, b_, want);              \
  } while (0)

static int same_double(double a, double b) {
  if (a != a || b != b)
    return a != a && b != b;
  return memcmp(&a, &b, sizeof a) == 0;
}

static int same_float(float a, float b) {
  if (a != a || b != b)
    return a != a && b != b;
  return memcmp(&a, &b, sizeof a) == 0;
}

static int same_ldouble(long double a, long double b) {
  if (a != a || b != b)
    return a != a && b != b;
  return memcmp(&a, &b, __LDBL_MANT_DIG__ == 64 ? 10 : sizeof a) == 0;
}

struct pf_case {
  const char* fmt;
  double v;
  const char* want;
};

static const struct pf_case pf_cases[] = {
#include "fmt-table.h"
};

struct sd_case {
  const char* s;
  double d;
  int ed, od;
  double f;
  int ef, of;
  long double l;
  int el, ol;
};

static const struct sd_case sd_cases[] = {
#include "fmt-strto-table.h"
};

static void test_printf_table(void) {
  unsigned i;

  for (i = 0; i < sizeof pf_cases / sizeof *pf_cases; i++) {
    char b[1200];
    snprintf(b, sizeof b, pf_cases[i].fmt, pf_cases[i].v);
    checks++;
    if (strcmp(b, pf_cases[i].want)) {
      fails++;
      if (fails < 40)
        printf("FAIL printf %s %a: got [%s], want [%s]\n", pf_cases[i].fmt, pf_cases[i].v, b, pf_cases[i].want);
    }
  }
}

static void test_printf_misc(void) {
  char b[300], big[4000];
  int n = -1, r, i;
  long long ll = -9223372036854775807LL - 1;

  SP("%d", "-5", -5);
  SP("%5d|%-5d|%05d|%+d|% d", "   42|42   |00042|+42| 42", 42, 42, 42, 42, 42);
  SP("%.5d|%8.3d|%-8.3d|%08.3d", "00042|     042|042     |     042", 42, 42, 42, 42);
  SP("%.0d|%.0d", "|1", 0, 1);
  SP("%u", "4294967295", -1);
  SP("%x|%X|%#x|%#X|%#o|%o", "ff|FF|0xff|0XFF|0377|377", 255, 255, 255, 255, 255, 255);
  SP("%#x|%#o|%#.0o|%#.3x", "0|0|0|0x0ff", 0, 0, 0, 255);
  SP("%hhd|%hd|%hhu|%hu", "-1|-1|255|65535", 255, 65535, -1, -1);
  SP("%ld|%lu", "-5|4294967291", -5L, (unsigned long)-5 & 0xffffffffUL);
  SP("%lld|%llx|%llu", "-9223372036854775808|8000000000000000|9223372036854775808", ll, ll, ll);
  SP("%jd|%ju|%zu|%td", "-9223372036854775808|18446744073709551615|255|-1", (intmax_t)ll, (uintmax_t)-1, (size_t)255,
     (ptrdiff_t)-1);
  SP("%c|%5c|%-5c|", "a|    b|c    |", 'a', 'b', 'c');
  SP("%s|%8s|%-8s|%.2s|%8.2s|", "abc|     abc|abc     |ab|      ab|", "abc", "abc", "abc", "abc", "abc");
  SP("%*d|%-*d|%.*d|%*.*d", "   42|42   |00042|  042", 5, 42, 5, 42, 5, 42, 5, 3, 42);
  SP("%*d", "42   ", -5, 42);
  SP("%.*s", "abcdef", -1, "abcdef");
  SP("%%|%d%%", "%|5%", 5);
#ifdef __APPLE__
  SP("%5%|%-3%|%y|", "    %|%  |y|", 0);
#endif
  SP("%f|%5.1f|%-6f|%06f|%+f|%F|%E|%G", "inf|  inf|inf   |   inf|+inf|INF|INF|INF", (double)INFINITY, (double)INFINITY,
     (double)INFINITY, (double)INFINITY, (double)INFINITY, (double)INFINITY, (double)INFINITY, (double)INFINITY);
  SP("%f|%-6e|%08g|%G", "-inf|-inf  |    -inf|-INF", -(double)INFINITY, -(double)INFINITY, -(double)INFINITY,
     -(double)INFINITY);
  SP("%f|%5.1f|%A", "nan|  nan|NAN", (double)NAN, (double)NAN, (double)NAN);
  SP("%s", "(null)", (char*)0);
  SP("%p", "0x1234", (void*)0x1234);
#ifdef __APPLE__
  SP("%p", "0x0", (void*)0);
#endif

  // %n stores the number of characters written so far, in the size of the length modifier.
  snprintf(b, sizeof b, "abc%nde", &n);
  CHECK(n == 3);
  {
    short sn = -1;
    signed char cn = -1;
    long ln = -1;
    long long lln = -1;

    snprintf(b, sizeof b, "ab%hn|%hhn|%ln|%lln", &sn, &cn, &ln, &lln);
    CHECK(sn == 2 && cn == 3 && ln == 4 && lln == 5);
  }

  // Return value and truncation.
  r = snprintf(b, 5, "%d", 123456);
  CHECK(r == 6 && !strcmp(b, "1234"));
  r = snprintf(NULL, 0, "%s-%d", "abc", 12);
  CHECK(r == 6);
  memset(b, 'x', sizeof b);
  r = snprintf(b, 1, "abc");
  CHECK(r == 3 && b[0] == 0 && b[1] == 'x');
  r = sprintf(b, "%3d|", 7);
  CHECK(r == 4 && !strcmp(b, "  7|"));

  // Long output goes through unchanged.
  memset(big, 'z', sizeof big);
  big[3000] = 0;
  r = snprintf(b, sizeof b, "%s", big);
  CHECK(r == 3000 && b[sizeof b - 1] == 0 && strlen(b) == sizeof b - 1);
  r = snprintf(big, sizeof big, "%.1000f", 1.0);
  CHECK(r == 1002 && big[0] == '1' && big[1] == '.' && big[1001] == '0' && big[1002] == 0);
  r = snprintf(big, sizeof big, "%.400f", 0x1p-1074);
  CHECK(r == 402);
  check_str(__LINE__, "%.20e of 2^-1074", (snprintf(b, sizeof b, "%.20e", 0x1p-1074), b), "4.94065645841246544177e-324");
  check_str(__LINE__, "%g of 2^-1074", (snprintf(b, sizeof b, "%g", 0x1p-1074), b), "4.94066e-324");
  r = snprintf(big, sizeof big, "%.0f", 1.7976931348623157e308);
  CHECK(r == 309 && !strncmp(big, "17976931348623157081452742373170435679807056752584499659891747680315726078002853876", 80));
  CHECK(!strcmp(big + 300, "124858368"));
  check_str(__LINE__, "%.0f of 2^100", (snprintf(b, sizeof b, "%.0f", 0x1p100), b), "1267650600228229401496703205376");
  check_str(__LINE__, "%.0f of ties", (snprintf(b, sizeof b, "%.0f %.0f %.0f", 0.5, 1.5, 2.5), b), "0 2 2");

  // dprintf and asprintf
  {
    int fd[2];
    char* as = 0;

    r = asprintf(&as, "%s=%d", "x", 7);
    CHECK(r == 3 && as && !strcmp(as, "x=7"));
    free(as);
    CHECK(pipe(fd) == 0);
    r = dprintf(fd[1], "%d-%s", 12, "ab");
    CHECK(r == 5);
    close(fd[1]);
    n = (int)read(fd[0], b, sizeof b);
    close(fd[0]);
    CHECK(n == 5 && !memcmp(b, "12-ab", 5));
  }

  // positional arguments
  SP("%2$s %1$s", "b a", "a", "b");
  SP("%1$d %1$d %2$s", "5 5 x", 5, "x");
  SP("%2$*1$d|", "   42|", 5, 42);
  SP("%1$.*2$f", "3.14", 3.14159, 2);

  // wide strings and characters
  SP("%ls|%lc|%5lc|%.3ls|", "hello|x|    y|hel|", L"hello", (wint_t)'x', (wint_t)'y', L"hello");
  (void)i;
}

#if __LDBL_MANT_DIG__ == 64
#define LD_X87 1
#else
#define LD_X87 0
#endif

#if LD_X87 && defined(__APPLE__)
// Darwin's %La for the 80-bit format has the top nibble of the mantissa before the point (0xcp-2 for 3.0L), not a
// normalized 1. The table is the output of macOS 26 for these values and formats.
static const long double ld_vals[] = {0.0L, -0.0L, 1.0L, 3.0L, 0.5L, 0.1L, 1.5L, 255.0L, 1e100L, 1e-100L, 1e4000L,
                                      1e-4940L, 3.6451995318824746e-4951L, 0x1p-16445L, 0x1.fffffffffffffffep16383L,
                                      INFINITY, -INFINITY, NAN, 123456789.0L, 7.0L, 15.0L, 16.0L, 0x1.8p0L};

static const struct {
  const char* fmt;
  int idx;
  const char* want;
} ld_cases[] = {
#include "fmt-ldouble-table.h"
};

static void test_printf_ldouble_hex(void) {
  size_t i;

  for (i = 0; i < sizeof ld_cases / sizeof *ld_cases; i++) {
    char b[200];

    snprintf(b, sizeof b, ld_cases[i].fmt, ld_vals[ld_cases[i].idx]);
    check_str(__LINE__, ld_cases[i].fmt, b, ld_cases[i].want);
  }
}
#endif

static void test_printf_long_double(void) {
#if LD_X87 && defined(__APPLE__)
  test_printf_ldouble_hex();
#endif
  SP("%Lf|%Lg|%Le", "0.100000|0.1|1.000000e-01", (long double)0.1, (long double)0.1, (long double)0.1);
  SP("%.20Lf", "0.10000000000000000555", (long double)0.1);
  SP("%Lg|%5.1Lf", "-2.5|  3.0", -2.5L, 2.99L);
#if defined(__APPLE__) && !LD_X87
  SP("%La|%La", "0x1.8p+1|0x1p+0", 3.0L, 1.0L);
#endif
  SP("%Lf|%Lf", "inf|-inf", (long double)INFINITY, -(long double)INFINITY);
#if LD_X87
  SP("%.25Lg", "0.3333333333333333333423684", 1.0L / 3);
  SP("%.30Lf", "0.333333333333333333342368351437", 1.0L / 3);
  SP("%Le", "1.000000e-4000", 1e-4000L);
  SP("%.25Le", "9.9999999999999999999654639e+3999", 1e4000L);
  SP("%.3Lf", "1.000", 1.0L);
  SP("%Lg", "3.6452e-4951", 0x1p-16445L);
  SP("%.0Lf", "18446744073709551616", 18446744073709551616.0L);
#endif
}

static void test_strtod(void) {
  unsigned i;

  for (i = 0; i < sizeof sd_cases / sizeof *sd_cases; i++) {
    const struct sd_case* c = &sd_cases[i];
    char* e;
    double d;
    float f;
    long double l;
    int er;

    errno = 0;
    d = strtod(c->s, &e);
    er = errno;
    checks++;
    if (!same_double(d, c->d) || (long)(e - c->s) != c->od || (c->ed >= 0 && er != c->ed)) {
      fails++;
      if (fails < 40)
        printf("FAIL strtod \"%s\": %a errno %d end %ld, want %a errno %d end %d\n", c->s, d, er, (long)(e - c->s),
               c->d, c->ed, c->od);
    }

    errno = 0;
    f = strtof(c->s, &e);
    er = errno;
    checks++;
    if (!same_float(f, (float)c->f) || (long)(e - c->s) != c->of || (c->ef >= 0 && er != c->ef)) {
      fails++;
      if (fails < 40)
        printf("FAIL strtof \"%s\": %a errno %d end %ld, want %a errno %d end %d\n", c->s, f, er, (long)(e - c->s),
               (float)c->f, c->ef, c->of);
    }

    errno = 0;
    l = strtold(c->s, &e);
    er = errno;
    checks++;
#if LD_X87
    if (!same_ldouble(l, c->l) || (long)(e - c->s) != c->ol || (c->el >= 0 && er != c->el)) {
      fails++;
      if (fails < 40)
        printf("FAIL strtold \"%s\": %La errno %d end %ld, want %La errno %d end %d\n", c->s, l, er, (long)(e - c->s),
               c->l, c->el, c->ol);
    }
#else
    if (!same_ldouble(l, c->d) || (long)(e - c->s) != c->od || (c->ed >= 0 && er != c->ed)) {
      fails++;
      if (fails < 40)
        printf("FAIL strtold \"%s\": %a errno %d end %ld\n", c->s, (double)l, er, (long)(e - c->s));
    }
#endif
  }

  CHECK(atof("2.5e2xyz") == 250.0);
  CHECK(atof("  -0.125") == -0.125);
  CHECK(atof("abc") == 0.0);
  CHECK(strtod("1e5", NULL) == 100000.0);
}

static void test_strtol(void) {
  char* e;
  const char* s;

  errno = 0;
  CHECK(strtol("  -123xyz", &e, 10) == -123 && !strcmp(e, "xyz") && errno == 0);
  CHECK(strtol("+7", &e, 10) == 7 && *e == 0);
  CHECK(strtol("0x1f", &e, 0) == 31 && *e == 0);
  CHECK(strtol("0x1f", &e, 16) == 31 && *e == 0);
  CHECK(strtol("0X1F", &e, 0) == 31);
  CHECK(strtol("017", &e, 0) == 15 && *e == 0);
  CHECK(strtol("017", &e, 10) == 17);
  CHECK(strtol("zz", &e, 36) == 35 * 36 + 35);
  CHECK(strtol("101", &e, 2) == 5);
  CHECK(strtol("129", &e, 8) == 10 && !strcmp(e, "9"));

  // "0x" without a hex digit parses the 0 only.
  s = "0xg";
  CHECK(strtol(s, &e, 0) == 0 && e == s + 1);
  s = "0x";
  CHECK(strtol(s, &e, 16) == 0 && e == s + 1);

  // No digits: endptr is the start of the string.
  s = "  abc";
  CHECK(strtol(s, &e, 10) == 0 && e == s);
  s = "-";
  CHECK(strtol(s, &e, 10) == 0 && e == s);
  s = "";
  CHECK(strtol(s, &e, 10) == 0 && e == s);

  // Overflow
  errno = 0;
  if (sizeof(long) == 8) {
    CHECK(strtol("9223372036854775807", &e, 10) == 9223372036854775807L && errno == 0);
    CHECK(strtol("9223372036854775808", &e, 10) == 9223372036854775807L && errno == ERANGE && !*e);
    errno = 0;
    CHECK(strtol("-9223372036854775808", &e, 10) == (-9223372036854775807L - 1) && errno == 0);
    CHECK(strtol("-9223372036854775809", &e, 10) == (-9223372036854775807L - 1) && errno == ERANGE);
    errno = 0;
    CHECK(strtoul("18446744073709551615", &e, 10) == 18446744073709551615UL && errno == 0);
    CHECK(strtoul("18446744073709551616", &e, 10) == 18446744073709551615UL && errno == ERANGE);
  } else {
    CHECK(strtol("2147483647", &e, 10) == 2147483647L && errno == 0);
    CHECK(strtol("2147483648", &e, 10) == 2147483647L && errno == ERANGE);
    errno = 0;
    CHECK(strtol("-2147483648", &e, 10) == (-2147483647L - 1) && errno == 0);
    CHECK(strtol("-2147483649", &e, 10) == (-2147483647L - 1) && errno == ERANGE);
    errno = 0;
    CHECK(strtoul("4294967295", &e, 10) == 4294967295UL && errno == 0);
    CHECK(strtoul("4294967296", &e, 10) == 4294967295UL && errno == ERANGE);
  }

  errno = 0;
  CHECK(strtoll("-9223372036854775808", &e, 10) == (-9223372036854775807LL - 1) && errno == 0);
  CHECK(strtoll("9223372036854775808", &e, 10) == 9223372036854775807LL && errno == ERANGE);
  errno = 0;
  CHECK(strtoull("18446744073709551615", &e, 10) == 18446744073709551615ULL && errno == 0);
  CHECK(strtoull("18446744073709551616", &e, 10) == 18446744073709551615ULL && errno == ERANGE);
  errno = 0;
  CHECK(strtoull("-1", &e, 10) == 18446744073709551615ULL && errno == 0);
  CHECK(strtoull("-18446744073709551615", &e, 10) == 1ULL && errno == 0);
  CHECK(strtoull("0xffffffffffffffff", &e, 0) == 18446744073709551615ULL && errno == 0);
  CHECK(strtoimax("-42", &e, 10) == -42);
  CHECK(strtoumax("42", &e, 10) == 42);

  // The value keeps accumulating digits after an overflow: endptr is behind all of them.
  errno = 0;
  CHECK(strtoull("99999999999999999999999x", &e, 10) == 18446744073709551615ULL && errno == ERANGE && *e == 'x');

  // Invalid base
  errno = 0;
  s = "123";
  CHECK(strtol(s, &e, 1) == 0 && errno == EINVAL);
  errno = 0;
  CHECK(strtol(s, &e, 37) == 0 && errno == EINVAL);

  CHECK(atoi("  -77x") == -77);
  CHECK(atol("123456") == 123456L);
  CHECK(atoll("-9000000000") == -9000000000LL);
  CHECK(atoi("2147483647") == 2147483647);
}

static void test_sscanf(void) {
  int a = -1, b = -1, n = -1, r;
  unsigned u = 0;
  long l = 0;
  long long ll = 0;
  short sh = 0;
  signed char sc = 0;
  char s1[40], s2[40], c1[4];
  double d = 0;
  float f = 0;
  long double ld = 0;
  void* p = 0;

  r = sscanf("12 -34", "%d %d", &a, &b);
  CHECK(r == 2 && a == 12 && b == -34);
  r = sscanf("  42abc", "%d%s", &a, s1);
  CHECK(r == 2 && a == 42 && !strcmp(s1, "abc"));
  r = sscanf("0x1f 017 99", "%i %i %i", &a, &b, &n);
  CHECK(r == 3 && a == 31 && b == 15 && n == 99);
  r = sscanf("ff 377 4294967295", "%x %o %u", &u, &a, &b);
  CHECK(r == 3 && u == 255 && a == 255 && (unsigned)b == 4294967295u);
  r = sscanf("-5 300 70000", "%hhd %hd %ld", &sc, &sh, &l);
  CHECK(r == 3 && sc == -5 && sh == 300 && l == 70000);
  r = sscanf("-9223372036854775807", "%lld", &ll);
  CHECK(r == 1 && ll == -9223372036854775807LL);
  r = sscanf("123456", "%3d%d", &a, &b);
  CHECK(r == 2 && a == 123 && b == 456);
  r = sscanf("abc def", "%s %s", s1, s2);
  CHECK(r == 2 && !strcmp(s1, "abc") && !strcmp(s2, "def"));
  r = sscanf("abcdef", "%3s%s", s1, s2);
  CHECK(r == 2 && !strcmp(s1, "abc") && !strcmp(s2, "def"));
  r = sscanf("abcd", "%2c%c", c1, c1 + 2);
  CHECK(r == 2 && c1[0] == 'a' && c1[1] == 'b' && c1[2] == 'c');
  r = sscanf("  x", "%c", c1);
  CHECK(r == 1 && c1[0] == ' ');
  r = sscanf("  x", " %c", c1);
  CHECK(r == 1 && c1[0] == 'x');
  r = sscanf("key=value;", "%[a-z]=%[^;]", s1, s2);
  CHECK(r == 2 && !strcmp(s1, "key") && !strcmp(s2, "value"));
  r = sscanf("]x", "%[]x]", s1);
  CHECK(r == 1 && !strcmp(s1, "]x"));
  r = sscanf("a-b", "%[a-]", s1);
  CHECK(r == 1 && !strcmp(s1, "a-"));
  r = sscanf("abc", "%*s%n", &n);
  CHECK(r == 0 && n == 3);
  r = sscanf("1 2 3", "%d %*d %d", &a, &b);
  CHECK(r == 2 && a == 1 && b == 3);
  r = sscanf("abc 5", "abc %d", &a);
  CHECK(r == 1 && a == 5);
  r = sscanf("100%", "%d%%", &a);
  CHECK(r == 1 && a == 100);
  r = sscanf("100 %", "%d %%", &a);
  CHECK(r == 1 && a == 100);
  r = sscanf("3.5 -1e2 0x1p4", "%f %lf %Lf", &f, &d, &ld);
  CHECK(r == 3 && f == 3.5f && d == -100.0 && ld == 16.0L);
  r = sscanf(".5e1x", "%lf%s", &d, s1);
  CHECK(r == 2 && d == 5.0 && !strcmp(s1, "x"));
  r = sscanf("inf nan -infinity", "%lf %lf %lf", &d, &d, &d);
  CHECK(r == 3 && isinf(d) && d < 0);
  r = sscanf("0.1", "%lf", &d);
  CHECK(r == 1 && d == 0.1);
  r = sscanf("0x1234", "%p", &p);
  CHECK(r == 1 && p == (void*)0x1234);
  r = sscanf("1234", "%p", &p);
  CHECK(r == 1 && p == (void*)0x1234);
  r = sscanf("12abc", "%d%n", &a, &n);
  CHECK(r == 1 && a == 12 && n == 2);

  // Return values at the end of the input and at a mismatch
  r = sscanf("", "%d", &a);
  CHECK(r == EOF);
  r = sscanf("   ", "%d", &a);
  CHECK(r == EOF);
  r = sscanf("abc", "%d", &a);
  CHECK(r == 0);
  r = sscanf("5", "%d %d", &a, &b);
  CHECK(r == 1 && a == 5);
  r = sscanf("5 x", "%d %d", &a, &b);
  CHECK(r == 1);
  r = sscanf("", "abc");
  CHECK(r == EOF);
  r = sscanf("x", "abc");
  CHECK(r == 0);
  r = sscanf("", "%n", &n);
  CHECK(r == 0 && n == 0);
  r = sscanf("-", "%d", &a);
  CHECK(r == 0 || r == EOF);
  r = sscanf("abc", "%s", s1);
  CHECK(r == 1);
  r = sscanf("", "%s", s1);
  CHECK(r == EOF);
  r = sscanf("", "%c", c1);
  CHECK(r == EOF);
  r = sscanf("x", "%[0-9]", s1);
  CHECK(r == 0);
}

static void test_fscanf(void) {
  int fd[2], a = 0, r;
  char s[40];
  double d = 0;
  FILE* fp;

  CHECK(pipe(fd) == 0);
  CHECK(write(fd[1], "42 hello 3.5\nrest", 17) == 17);
  close(fd[1]);
  fp = fdopen(fd[0], "r");
  CHECK(fp != NULL);
  r = fscanf(fp, "%d %s %lf", &a, s, &d);
  CHECK(r == 3 && a == 42 && !strcmp(s, "hello") && d == 3.5);
  r = fscanf(fp, "%s", s);
  CHECK(r == 1 && !strcmp(s, "rest"));
  r = fscanf(fp, "%d", &a);
  CHECK(r == EOF);
  fclose(fp);
}

int main(void) {
  test_printf_table();
  test_printf_misc();
  test_printf_long_double();
  test_strtod();
  test_strtol();
  test_sscanf();
  test_fscanf();
  printf("fmt: %d checks, %d failed\n", checks, fails);
  return fails != 0;
}
