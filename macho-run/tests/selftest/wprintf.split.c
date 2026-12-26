//--- wprintf.c
/* swprintf and vswprintf: the result, errno and the buffer, as the code points of the wide characters. */
#include <errno.h>
#include <float.h>
#include <locale.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

static wchar_t b[512];

static void show(int line, int r) {
  int i;

  printf("%d: %d %s \"", line, r, r >= 0 ? "" : errno == EOVERFLOW ? "EOVERFLOW" : errno == EINVAL ? "EINVAL"
                                               : errno == EILSEQ ? "EILSEQ" : "errno");
  for (i = 0; b[i] && i < 60; i++) {
    if (b[i] >= 32 && b[i] < 127)
      printf("%c", (int)b[i]);
    else
      printf("\\x%x", (unsigned)b[i]);
  }
  printf(b[i] ? "...\" %d\n" : "\" %d\n", (int)wcslen(b));
}

#define T(n, ...) (wmemset(b, L'#', 511), errno = 0, show(__LINE__, swprintf(b, n, __VA_ARGS__)))

static int v(const wchar_t* f, ...) {
  va_list ap;
  int r;

  va_start(ap, f);
  r = vswprintf(b, 512, f, ap);
  va_end(ap);
  return r;
}

static void run(void) {
  int n = 0, r;

#if LDBL_MAX_EXP > DBL_MAX_EXP /* x87: a value that no double holds; arm64 has no wider long double */
  long double big = DBL_MAX;
  char c[512];
  int i;

  big *= 100.0;
  r = swprintf(b, 512, L"%Lf", big);
  if (r != 318 || snprintf(c, sizeof c, "%Lf", big) != 318)
    printf("%%Lf: %d\n", r);
  for (i = 0; i < r; i++)
    if (b[i] != c[i]) {
      printf("%%Lf: differs at %d\n", i);
      break;
    }
#endif
  T(512, L"%f %.3e %g %a", -DBL_MAX, 12345.678, 1e-10, 1.0);
  T(512, L"[%5d|%-5u|%05x|%#o|%+lld|%zu]", -42, 7u, 255u, 8u, 1234567890123LL, (size_t)9);
  T(512, L"[%5s|%-5s|%.2s|%05s]", "ab", "cd", "efg", "h");
  T(512, L"[%5ls|%-5ls|%.2ls]", L"ab", L"cd", L"efg");
  T(512, L"[%c|%3c|%-3lc|%%]", 'x', 'y', (wint_t)L'z');
  T(512, L"%2$ls %1$d", 5, L"pos");
  T(512, L"ab%ncd", &n);
  printf("n %d\n", n);
  T(512, L"\x3b1 [%4ls|%.1ls|%lc]", L"\x3b2\x3b3", L"\x3b4\x3b5", (wint_t)0x20ac);
  T(4, L"abc");
  T(4, L"abcd");
  T(4, L"%d", 123456);
  T(1, L"x");
  T(1, L"%s", "");
  wmemset(b, 0, 512);
  b[0] = L'q';
  errno = 0;
  r = swprintf(b, 0, L"x");
  show(__LINE__, r);
  show(__LINE__, v(L"%d-%ls-%s", 1, L"two", "three"));
}

/* wcstod and wcstoll read numbers that are longer than any fixed buffer. */
static void long_numbers(void) {
  wchar_t* end;
  double d;
  long long l;

  wmemset(b, L'0', 511);
  b[511] = 0;
  wmemcpy(b + 500, L"12345x", 6);
  b[506] = 0;
  l = wcstoll(b, &end, 10);
  printf("%lld %d\n", l, (int)(end - b));

  wmemset(b, L'9', 400);
  b[400] = 0;
  errno = 0;
  d = wcstod(b, &end);
  printf("%g %d %d\n", d, errno == ERANGE, (int)(end - b));
}

int main(void) {
  run();
  long_numbers();
  if (setlocale(LC_ALL, "en_US.UTF-8")) {
    T(512, L"[%5s|%.2s|%c]", "\xce\xb1\xce\xb2", "\xe2\x82\xac\xce\xb3\xce\xb4", 'x');
    T(512, L"%ls \x3b1", L"\x3b2\x1f600");
  }
  return 0;
}
//--- wprintf.expected
56: 340  "-17976931348623157081452742373170435679807056752584499659891..." 340
57: 40  "[  -42|7    |000ff|010|+1234567890123|9]" 40
58: 22  "[   ab|cd   |ef|0000h]" 22
59: 16  "[   ab|cd   |ef]" 16
60: 13  "[x|  y|z  |%]" 13
61: 5  "pos 5" 5
62: 4  "abcd" 4
n 2
64: -1 EILSEQ "############################################################..." 511
65: 3  "abc" 3
66: -1 EOVERFLOW "abc" 3
67: -1 EOVERFLOW "123" 3
68: -1 EOVERFLOW "" 0
69: 0  "" 0
74: -1 EINVAL "q" 1
75: 11  "1-two-three" 11
12345 505
inf 1 400
102: 12  "[   \x3b1\x3b2|\x20ac\x3b3|x]" 12
103: 4  "\x3b2\x1f600 \x3b1" 4
