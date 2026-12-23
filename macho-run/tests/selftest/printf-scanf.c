// printf and scanf corner cases (zero padding of strings, wide characters in the C locale, hex float rounding, %n$ in
// scanf, backtracking): the output of macOS 26 for the same source is in printf-scanf.expected.
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <locale.h>
#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <float.h>

static const char* opaque(const char* s) {
  const char* volatile v = s;
  return v;
}

static void show(const char* what, int r, const char* buf) {
  printf("%-28s r=%d [", what, r);
  for (; *buf; buf++) {
    if (*buf >= 32 && *buf < 127)
      putchar(*buf);
    else
      printf("\\x%02x", (unsigned char)*buf);
  }
  printf("]\n");
}

#define P(...)                                \
  do {                                        \
    char b_[512];                             \
    int r_ = snprintf(b_, sizeof b_, __VA_ARGS__); \
    show(#__VA_ARGS__, r_, b_);               \
  } while (0)

static int vs(char* b, size_t n, const char* f, ...) {
  va_list ap;
  int r;

  va_start(ap, f);
  r = vsnprintf(b, n, f, ap);
  va_end(ap);
  return r;
}

int main(void) {
  char b[256];
  setvbuf(stdout, NULL, _IONBF, 0);
  int n = -1, k;
  short sh = -1;
  signed char sc = -1;
  long ln = -1;
  long long lln = -1;
  void* np = NULL;
  wchar_t wc = 0xe9;

  P("%s|%.3s|%10s|%-10s|", opaque("abc"), opaque("abcdef"), opaque("ab"), opaque("ab"));
  P("%s", (char*)NULL);
  P("%.2s", (char*)NULL);
  P("%10s|", (char*)NULL);
  P("%p|%p|%20p|%-20p|", (void*)0, (void*)0x1234, (void*)0x1234, (void*)0x1234);
  P("%#p|%.8p|%010p|%+p", (void*)0x1234, (void*)0x1234, (void*)0x1234, (void*)0x1234);
  P("%c|%5c|%-5c|", 'a', 'b', 'c');
  P("%c", 0);
  P("%5c|%c", 0, 'x');
  P("%d|%i|%u|%o|%x|%X", -5, -5, -5, -5, -5, -5);
  P("%hhd|%hd|%d|%ld|%lld|%jd|%zd|%td|%qd", 300, 70000, 1, 2L, 3LL, (intmax_t)4, (ssize_t)5, (ptrdiff_t)6, 7LL);
  P("%hhu|%hu|%hhx|%hx", -1, -1, -1, -1);
  P("%+d|% d|%+ d|% +d|%+u", 5, 5, 5, 5, 5);
  P("%05d|%-5d|%-05d|%5.3d|%05.3d|%.0d|%.0d|%5.0d|", 42, 42, 42, 42, 42, 0, 1, 0);
  P("%#x|%#X|%#o|%#x|%#o|%#.0x|%#.0o", 255, 255, 8, 0, 0, 0, 0);
  P("%#010x|%#-10x|%.5x|%#.5x", 255, 255, 255, 255);
  P("%*d|%-*d|%*d", 5, 1, 5, 2, -5, 3);
  P("%.*d|%.*d", 3, 1, -3, 2);
  P("%*.*d", 6, 4, 7);
  P("%1$d %1$d %2$s", 5, opaque("x"));
  P("%2$d %1$d", 1, 2);
  P("%1$*2$d|", 7, 5);
  P("%%|%5%|%-5%|%05%|");
  P("%y|%z|%l|%ll|%h|%hh|%j|%t|%L|%q");
  P("%");
  P("abc%");
  P("%5");
  P("%-");
  P("%ld %Ld %lld %llld", 1L, 2LL, 3LL, 4LL);
  P("%e|%E|%f|%F|%g|%G|%a|%A", 1.5, 1.5, 1.5, 1.5, 1.5, 1.5, 1.5, 1.5);
  P("%e|%f|%g|%a", 0.0, 0.0, 0.0, 0.0);
  P("%e|%f|%g|%a", -0.0, -0.0, -0.0, -0.0);
  P("%f|%F|%e|%E|%g|%G|%a|%A", INFINITY, INFINITY, INFINITY, INFINITY, INFINITY, INFINITY, INFINITY, INFINITY);
  P("%f|%F|%e|%g|%a|%A", NAN, NAN, NAN, NAN, NAN, NAN);
  P("%f|%f", -NAN, -INFINITY);
  P("%10f|%-10f|%010f|%+f|% f", INFINITY, INFINITY, INFINITY, INFINITY, INFINITY);
  P("%10f|%-10f|%010f|%+f|% f", NAN, NAN, NAN, NAN, NAN);
  P("%.0f|%.0f|%.0f|%.0f|%.0f|%.0f", 0.5, 1.5, 2.5, 3.5, -0.5, 0.49999999999999994);
  P("%.1f|%.1f|%.1f|%.2f|%.2f", 0.05, 0.15, 0.25, 1.005, 2.675);
  P("%#.0f|%#.0e|%#g|%#.3g|%#.0g", 1.0, 1.0, 1.0, 1.0, 1.0);
  P("%g|%g|%g|%g|%g|%g", 100000.0, 1000000.0, 1e-4, 1e-5, 123456789.0, 0.0001234);
  P("%.3g|%.10g|%.0g|%.1g|%g", 1234.5678, 1234.5678, 1234.5678, 0.00015, 1e100);
  P("%e|%.0e|%.10e|%12.3e|%-12.3e|", 12345.678, 12345.678, 12345.678, 12345.678, 12345.678);
  P("%f|%.20f|%.0f|%f", 1e15, 0.1, 1e22, 1e300);
  P("%f", DBL_MAX);
  P("%.15g|%.17g|%.16g", 0.1, 0.1, 0.1);
  P("%g|%g|%g", 5e-324, 2.2250738585072014e-308, 1.7976931348623157e308);
  P("%a|%a|%a|%a|%a|%.3a|%.0a|%a", 1.0, 0.5, 3.0, 5e-324, 2.2250738585072014e-308, 3.14159, 1.5, 0.1);
  P("%10.3a|%-12a|%012a|%+a|% a|%#a|%#.0a", 3.0, 3.0, 3.0, 3.0, 3.0, 1.0, 1.0);
  P("%Lf|%Lg|%Le|%.3Lf", 1.5L, 1.5L, 1.5L, 2.25L);
  P("%'d|%'d|%'f", 1234567, 12, 1234567.5);
  P("%s|%ls|%lc|%S|%C", opaque("é"), L"\xe9\x20ac", wc, L"\xe9", wc);
  P("%ls", L"\x1F600");
  P("%.1ls|%.2ls|%.3ls", L"\xe9\xe9", L"\xe9\xe9", L"\xe9\xe9");
  P("%5lc|%-5lc|", wc, wc);
  P("%lc", (wint_t)0);
  P("%ls", (wchar_t*)NULL);
  P("%lc", (wint_t)0xd800);
  P("%lc", (wint_t)0x110000);
  P("%ls", L"a\xd800z");
  P("%m|%@");
  P("%n", &n);
  P("abc%ndef|%hhn", &n, &sc);
  P("%hn|%ln|%lln|%jn|%zn|%tn", &sh, &ln, &lln, (intmax_t*)&lln, (size_t*)&ln, (ptrdiff_t*)&ln);
  k = snprintf(b, sizeof b, "ab%ncd", &n);
  printf("n=%d k=%d sh=%d sc=%d ln=%ld lln=%lld\n", n, k, sh, sc, ln, lln);
  k = snprintf(b, 3, "%s", opaque("abcdef"));
  show("snprintf size 3", k, b);
  k = snprintf(b, 1, "%s", opaque("abcdef"));
  show("snprintf size 1", k, b);
  b[0] = 'z';
  k = snprintf(b, 0, "%s", opaque("abcdef"));
  printf("snprintf size 0: r=%d b0=%c\n", k, b[0]);
  k = snprintf(NULL, 0, "%d%s", 123, opaque("xyz"));
  printf("snprintf NULL: r=%d\n", k);
  errno = 0;
  k = vs(b, sizeof b, "%d%%", 50);
  show("vsnprintf", k, b);
  k = sprintf(b, "%s=%d", opaque("v"), 7);
  show("sprintf", k, b);
  errno = 0;
  k = snprintf(b, sizeof b, "%ls", L"a\x7fffffff");
  printf("bad wide: r=%d errno=%d\n", k, errno);
  errno = 0;
  k = snprintf(b, sizeof b, "%1$d %3$d", 1, 2, 3);
  show("hole in positional", k, b);
  {
    char* p = NULL;

    k = asprintf(&p, "%d-%s", 5, opaque("x"));
    printf("asprintf r=%d [%s]\n", k, p);
    free(p);
  }
  // Hex floats: Darwin rounds up only when the next digit is above 8, or 8 followed by an odd digit.
  {
    static const double dv[] = {0x1.8p0, 0x1.cp0, 0x1.4p0, 0x1.8p1, 0x1.9p0, 0x1.fp0, 0x1.f8p0, 0x1.08p0, 0x1.18p0, 0x1.88p0, 0x1.f801p0, 0x1.8000001p0, 0x1.1fffffp0, 0x1.fffffffffffffp0, 0x1.ffffffffffff8p0,
                                0x1.ffffffffffff9p0, 0x1.81p0, 0x1.801p0, 0x1.8001p0, 0x1.8fp0, 0x1.f81p0, 0x1.f88p0, 0x1.f7fp0, 0x1.081p0, 0x1.181p0, 0x1.781p0, 0x1.78p0, 0x1.8p100, 0x1.8p-1};
    unsigned i;

    for (i = 0; i < sizeof dv / sizeof *dv; i++) {
      int r1, r2, r3, r4;
      char b1[64], b2[64], b3[64], b4[64];

      r1 = snprintf(b1, sizeof b1, "%.0a", dv[i]);
      r2 = snprintf(b2, sizeof b2, "%.1a", dv[i]);
      r3 = snprintf(b3, sizeof b3, "%.2a", dv[i]);
      r4 = snprintf(b4, sizeof b4, "%.12a", dv[i]);
      printf("%a: %s %s %s %s %d\n", dv[i], b1, b2, b3, b4, r1 + r2 + r3 + r4);
    }
  }
  // The 0 flag pads strings and characters with zeros on Darwin.
  P("[%05s][%05c][%05%%][%05y][%-05s][%05p][%05.1s][%05ls][%05lc]", opaque("ab"), 'c', opaque("ab"), (void*)0x12, opaque("xyz"), L"ab", (wint_t)'z');
  P("[%05d][%0-5d][%-05d][%05f][%05e][%05a][%05g][%05s]", 12, 12, 12, 1.5, 1.5, 1.5, 1.5, opaque("x"));
  P("[%+s][% s][%#s][%+c][%+5s]", opaque("a"), opaque("b"), opaque("c"), 'd', opaque("e"));
  // scanf family
  {
    int a, c, d;
    unsigned u;
    long l;
    double f;
    float g;
    char s[32], t[32], ch;
    char set[32];
    void* ptr = NULL;
    short h;
    long long q;

#define SC(str, ...)                                    \
  do {                                                  \
    int r_ = sscanf(opaque(str), __VA_ARGS__);          \
    printf("sscanf(%s, %s) = %d\n", #str, #__VA_ARGS__, r_); \
  } while (0)
    a = c = d = -9;
    SC("12 34 56", "%d %d %d", &a, &c, &d);
    printf("  %d %d %d\n", a, c, d);
    a = c = -9;
    SC("12,34", "%d,%d", &a, &c);
    printf("  %d %d\n", a, c);
    SC("12 abc", "%d %d", &a, &c);
    SC("", "%d", &a);
    SC("  ", "%d", &a);
    SC("x", "%d", &a);
    SC("", "%s", s);
    SC("", "x");
    SC("x", "x");
    SC("y", "x");
    SC("12", "%d%n", &a, &c);
    printf("  %d %d\n", a, c);
    SC("0x1f 017 99", "%i %i %i", &a, &c, &d);
    printf("  %d %d %d\n", a, c, d);
    SC("0x1f 1f", "%x %x", &a, &c);
    printf("  %d %d\n", a, c);
    SC("-5 +6", "%u %u", &u, &u);
    printf("  %u\n", u);
    SC("123456789012", "%d", &a);
    printf("  %d\n", a);
    SC("123456789012", "%ld %n", &l, &a);
    printf("  %ld\n", l);
    SC("99999999999999999999", "%ld", &l);
    printf("  %ld\n", l);
    SC("  hello world", "%s %s", s, t);
    printf("  [%s] [%s]\n", s, t);
    SC("abcdef", "%3s%s", s, t);
    printf("  [%s] [%s]\n", s, t);
    SC("abcdef", "%c%c", &ch, &ch);
    SC("abcdef", "%3c", s);
    printf("  [%.3s]\n", s);
    SC("ab", "%3c", s);
    SC("a b", "%c %c", &ch, &ch);
    SC("a b", "%c%c", &ch, &ch);
    SC("abc123", "%[a-z]%d", s, &a);
    printf("  [%s] %d\n", s, a);
    SC("abc123", "%[^0-9]%[0-9]", s, t);
    printf("  [%s] [%s]\n", s, t);
    SC("a-b]c", "%[a-]", s);
    printf("  [%s]\n", s);
    SC("]abc", "%[]a]", s);
    printf("  [%s]\n", s);
    SC("abc", "%[]", s);
    SC("123", "%[", s);
    SC("xyz", "%[^]", s);
    SC("1.5 2.5e1 -.5", "%f %lf %f", &g, &f, &g);
    printf("  %g %g\n", f, g);
    SC("inf nan -inf", "%lf %lf %lf", &f, &f, &f);
    printf("  %g\n", f);
    SC("0x1.8p1", "%lf", &f);
    printf("  %g\n", f);
    SC("1e", "%lf", &f);
    SC("1e5", "%lf", &f);
    printf("  %g\n", f);
    SC("1.5abc", "%lf%s", &f, s);
    printf("  %g [%s]\n", f, s);
    SC("1e400", "%lf", &f);
    printf("  %g\n", f);
    SC("5 6", "%*d %d", &a);
    printf("  %d\n", a);
    SC("5 6", "%*d %*d %d", &a);
    SC("abc", "%*s", s);
    SC("hello", "%hhd", &sc);
    SC("300", "%hhd", &sc);
    printf("  %d\n", sc);
    SC("70000", "%hd", &h);
    printf("  %d\n", h);
    SC("12345678901", "%lld", &q);
    printf("  %lld\n", q);
    SC("0x1234abcd", "%p", &ptr);
    printf("  %d\n", ptr == (void*)0x1234abcd);
    SC("(nil)", "%p", &ptr);
    SC("0", "%p", &ptr);
    printf("  %p\n", ptr);
    SC("abc", "abc%n", &a);
    printf("  %d\n", a);
    SC("abc def", "abc%n def%n", &a, &c);
    printf("  %d %d\n", a, c);
    SC("a  b", "a b%n", &a);
    SC("100%", "%d%%", &a);
    SC("100 %", "%d %%", &a);
    SC("5", "%d %d", &a, &c);
    SC("5\n", "%d\n%d", &a, &c);
    SC("12abc", "%2d%s", &a, s);
    printf("  %d [%s]\n", a, s);
    SC("-", "%d", &a);
    SC("+5", "%d", &a);
    SC("- 5", "%d", &a);
    SC("0x", "%x", &a);
    SC("0xg", "%x", &a);
    SC("08", "%i", &a);
    printf("  %d\n", a);
    SC("1 2", "%1$d %2$d", &a, &c);
    SC("é", "%lc", &wc);
    SC("abc", "%ls", (wchar_t[8]){0});
    SC("é1", "%ls", (wchar_t[8]){0});
    SC("hello", "%2$s", s, t);
    SC("a b c", "%s %n%s", s, &a, t);
    printf("  [%s] %d [%s]\n", s, a, t);
    SC("1 2", "%1$d %2$d", &a, &c);
    printf("  %d %d\n", a, c);
    SC("5 6", "%2$d %1$d", &a, &c);
    printf("  %d %d\n", a, c);
    SC("hello", "%2$s", s, t);
    printf("  [%s]\n", t);
    SC("0x", "%x%n", &a, &c);
    printf("  %d %d\n", a, c);
    SC("0xz", "%i%s", &a, s);
    printf("  %d [%s]\n", a, s);
    SC("1e", "%lf%s", &f, s);
    printf("  %g [%s]\n", f, s);
    SC("1e+x", "%lf%s", &f, s);
    printf("  %g [%s]\n", f, s);
    SC("0x1p", "%lf%s", &f, s);
    printf("  %g [%s]\n", f, s);
    SC("0x", "%lf%s", &f, s);
    printf("  %g [%s]\n", f, s);
    SC("infinit", "%lf%s", &f, s);
    printf("  %g [%s]\n", f, s);
    SC("nan(a b)", "%lf%s", &f, s);
    printf("  [%s]\n", s);
    SC("12:34:56", "%d:%d:%d", &a, &c, &d);
    SC("tab\there", "%s%s", s, t);
    SC("1", "%d%d", &a, &c);
    SC("1 ", "%d%d", &a, &c);
    SC("1,", "%d,%d", &a, &c);
    SC("  5", "%d", &a);
    SC("5  ", "%d%n", &a, &c);
    printf("  %d\n", c);
    SC("5  ", "%d  %n", &a, &c);
    printf("  %d\n", c);
    SC("A", "%c", &ch);
    SC("\n", "%c", &ch);
    SC("\n5", "%*c%d", &a);
    SC(" \n 5", "%d", &a);
    SC("abcdefghijklmnopqrstuvwxyz0123456789", "%31s", s);
    printf("  [%s]\n", s);
    SC("abc-b]x", "%[c-a]", s);
    printf("  [%s]\n", s);
    SC("abcde-x", "%[a-c-e]", s);
    printf("  [%s]\n", s);
    SC("-./0a", "%[--0]", s);
    printf("  [%s]\n", s);
  }
  // fscanf and %n on streams
  {
    FILE* f = fmemopen((void*)"12 abc 3.5\nline two\n", 21, "r");
    int a;
    char s[16], line[32];
    double d;

    k = fscanf(f, "%d %s %lf", &a, s, &d);
    printf("fscanf %d: %d [%s] %g pos=%ld\n", k, a, s, d, ftell(f));
    k = fscanf(f, " %31[^\n]", line);
    printf("fscanf line %d: [%s]\n", k, line);
    k = fscanf(f, "%d", &a);
    printf("fscanf eof %d feof=%d\n", k, feof(f));
    fclose(f);
  }
  return 0;
}
