// strtod has a short path for decimal numbers of up to 19 digits without an exponent (libc/stdlib/strtod.c). It returns
// the same bits, end and errno as the way through big integers, which "e0" after the number selects.
#include <errno.h>
#include <fenv.h>
#include <locale.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <xlocale.h>

static int fail;

#define CHECK(cond)                                                          \
  do {                                                                       \
    if (!(cond)) {                                                           \
      fprintf(stderr, "strtod-short: line %d: %s\n", __LINE__, #cond);       \
      fail = 1;                                                              \
    }                                                                        \
  } while (0)

static uint64_t bits(double d) {
  uint64_t u;

  memcpy(&u, &d, sizeof u);
  return u;
}

// NUMBER is a complete number, REST follows it and does not belong to it.
static void same(const char* number, const char* rest) {
  char a[128], b[128], *ea, *eb;

  snprintf(a, sizeof a, "%s%s", number, rest);
  snprintf(b, sizeof b, "%se0", number);
  errno = 0;
  double x = strtod(a, &ea);
  int x_errno = errno;

  errno = 0;
  double y = strtod(b, &eb);

  if (bits(x) != bits(y) || x_errno != errno || ea != a + strlen(number) || eb != b + strlen(b)) {
    fprintf(stderr, "strtod-short: \"%s\": %a, end %d, errno %d; with e0: %a, end %d, errno %d\n", a, x, (int)(ea - a),
            x_errno, y, (int)(eb - b), errno);
    fail = 1;
  }
}

static void is(const char* s, double value, int end) {
  char* e;
  double d = strtod(s, &e);

  if (bits(d) != bits(value) || e != s + end) {
    fprintf(stderr, "strtod-short: \"%s\": %a, end %d, expected %a, end %d\n", s, d, (int)(e - s), value, end);
    fail = 1;
  }
}

static uint64_t random_bits(void) {
  static uint64_t x = 88172645463325252u;

  x ^= x << 13;
  x ^= x >> 7;
  return x ^= x << 17;
}

// DIGITS digits with the point after POINT of them, no point if POINT < 0
static void number(char* s, int digits, int point) {
  if (random_bits() & 1)
    *s++ = random_bits() & 1 ? '-' : '+';
  for (int i = 0; i < digits; i++) {
    if (i == point)
      *s++ = '.';
    *s++ = (char)('0' + random_bits() % 10);
  }
  if (point == digits)
    *s++ = '.';
  *s = 0;
}

static void numbers(int rounds) {
  char s[64];

  for (int i = 0; i < rounds; i++) {
    int digits = 1 + (int)(random_bits() % 22);

    number(s, digits, (int)(random_bits() % (unsigned)(digits + 2)) - 1);
    same(s, i % 3 == 0 ? "" : i % 3 == 1 ? " 1" : ",");
  }

  // The digits as an integer around 2^53, with every position of the point.
  for (int d = -20; d <= 20; d++)
    for (int point = 0; point <= 16; point++) {
      char n[24];

      snprintf(n, sizeof n, "%llu", (1ull << 53) + (unsigned long long)(long long)d);
      snprintf(s, sizeof s, "%.*s.%s", point, n, n + point);
      same(s, "");
    }
}

#pragma STDC FENV_ACCESS ON
// The floating-point flags that are set after strtod or strtold has read S, with BEFORE set before.
static int flags(const char* s, int is_long, int before) {
  volatile double d;

  feclearexcept(FE_ALL_EXCEPT);
  feraiseexcept(before);
  if (is_long)
    d = (double)strtold(s, NULL);
  else
    d = strtod(s, NULL);
  (void)d;
  int r = fetestexcept(FE_ALL_EXCEPT);
  feclearexcept(FE_ALL_EXCEPT);
  return r;
}

// Only the short path sets the inexact flag, for a result that is not exact, and leaves the other flags alone. Unicorn
// does not set the flag in every inexact division: UNICORN=1 leaves out the checks that need it.
static void inexact(void) {
  int reliable = !getenv("UNICORN");
#if defined(__x86_64__) || defined(__i386__) || defined(__arm64__)
  int set = FE_INEXACT;
#else
  int set = 0; // no short path
#endif

  CHECK(flags("0.5", 0, 0) == 0);
  CHECK(!reliable || flags("0.1", 0, 0) == set);
  CHECK(flags("0.1e0", 0, 0) == 0);
  CHECK(flags("0.5", 0, FE_DIVBYZERO) == FE_DIVBYZERO);
  CHECK(!reliable || flags("0.1", 0, FE_DIVBYZERO) == (FE_DIVBYZERO | set));
  CHECK(flags("0.5", 0, FE_INEXACT) == FE_INEXACT);
  if (sizeof(long double) == sizeof(double)) {
    CHECK(flags("0.5", 1, 0) == 0);
    CHECK(!reliable || flags("0.1", 1, 0) == set);
    CHECK(flags("0.1e0", 1, 0) == 0);
  }

#if defined(__x86_64__) || defined(__i386__)
  // With the exception enabled, an inexact division would end the program.
  unsigned csr = __builtin_ia32_stmxcsr();
  __builtin_ia32_ldmxcsr((csr & ~0x3fu) & ~0x1000u);
  double d = strtod("0.1", NULL);
  unsigned after = __builtin_ia32_stmxcsr();
  __builtin_ia32_ldmxcsr(csr);
  CHECK(d == 0.1 && !(after & 0x20));
#endif
}
#pragma STDC FENV_ACCESS OFF

int main(void) {
  static const char* const some[] = {
      "0", "-0", "+0", "0.0", "-0.0", "1.", ".5", "-.5", "00000000000000000001", "0000000000000000001",
      "0.0000000000000000001", "0.000000000000000001", "0.00000000000000000001", "9007199254740991", "9007199254740992",
      "9007199254740993", "900719925474099.1", "0.9007199254740991", "0.1", "0.3", "123456789012345678",
      "1234567890123456789", "12345678901234567890", "1.234567890123456789", "1.2345678901234567890",
      "0.500000000000000166", "0.50000000000000016653345369377348106354475021362304687", "1.00000000000000011102230246",
      "18446744073709551616", "184467440737095516160", "36893488147419103232.5",
      "100000000000000000000000000000000000000000000000000000000000",
  };
  int rounds = getenv("ROUNDS") ? atoi(getenv("ROUNDS")) : 20000;
  char* e;

  for (size_t i = 0; i < sizeof some / sizeof *some; i++) {
    same(some[i], "");
    same(some[i], "x");
    same(some[i], "-");
    if (strchr(some[i], '.'))
      same(some[i], ".5");
  }

  is(".", 0, 0);
  is("-.", 0, 0);
  is("-", 0, 0);
  is("+-1", 0, 0);
  is("", 0, 0);
  is(".e1", 0, 0);
  is("1e", 1, 1);
  is("1e+", 1, 1);
  is("1.5e-", 1.5, 3);
  is("1.5e2", 150, 5);
  is("1.5E2", 150, 5);
  is("-15e-1", -1.5, 6);
  is(" \t\n-1.5", -1.5, 7);
  is("0x", 0, 1);
  is("0x1p4", 16, 5);
  is("-0X1.8", -1.5, 6);
  is("1..5", 1, 2);
  is("1.5.5", 1.5, 3);
  is("1,5", 1, 1);
  is("-inf", -1.0 / 0.0, 4);
  numbers(rounds);

  inexact();

  // The errno of an earlier error stays.
  errno = EDOM;
  CHECK(strtod("2.5", NULL) == 2.5 && errno == EDOM);

  // The result does not depend on the rounding mode of the program. (That of macOS does: this part fails there.)
  static const int modes[] = {FE_UPWARD, FE_DOWNWARD, FE_TOWARDZERO, FE_TONEAREST};
  for (int i = 0; i < 4; i++) {
    double expected = strtod("-0.1e0", NULL), zero = strtod("-0.0", NULL);

    CHECK(fesetround(modes[i]) == 0);
    double d = strtod("-0.1", NULL), u = strtod("0.3", NULL), v = strtod("0.3e0", NULL);
    CHECK(fegetround() == modes[i]);
    fesetround(FE_TONEAREST);
    CHECK(bits(d) == bits(expected) && bits(u) == bits(v) && bits(zero) == 1ull << 63);
  }

  // Another decimal point
  locale_t de = newlocale(LC_ALL_MASK, "de_DE.UTF-8", NULL);
  if (de) {
    CHECK(strtod_l("1,5", &e, de) == 1.5 && *e == 0);
    CHECK(strtod_l("1.5", &e, de) == 1 && *e == '.');
    CHECK(strtod_l("1.5", &e, NULL) == 1.5 && *e == 0);
    freelocale(de);
  } else {
    CHECK(!"no locale de_DE.UTF-8");
  }

  if (!fail)
    puts("strtod-short: ok");
  return fail;
}
