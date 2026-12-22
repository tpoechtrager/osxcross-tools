/* swscanf and fwscanf: conversions of wide input, %s into char, %[ sets (without ranges, as in the BSD libc),
   whitespace and input failures. The expected text is that of the program on macOS 26. */
#include <errno.h>
#include <locale.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wchar.h>
#include <wctype.h>
#include <xlocale.h>
static int en(int e) { return e == EILSEQ ? 92 : e == EOVERFLOW ? 84 : e; }
static void pw(const char* tag, const wchar_t* w, int n) {
  printf("%s [", tag);
  for (int i = 0; i < n; i++)
    if (w[i] >= 32 && w[i] < 127) putchar((int)w[i]); else printf("\\%x", (unsigned)w[i]);
  printf("]\n");
}
static FILE* mk(const char* s) { FILE* f = tmpfile(); write(fileno(f), s, strlen(s)); lseek(fileno(f), 0, SEEK_SET); return f; }
int main(void) {
  for (int l = 0; l < 2; l++) {
    printf("== %s\n", setlocale(LC_ALL, l ? "en_US.UTF-8" : "C"));
    int a, b, r, n; wchar_t w[64], w2[64]; char s[64], s2[64]; double d; unsigned x; wchar_t wc = 0;
    r = swscanf(L"12 -34 0x1f 3.5e2 end", L"%d %i %x %lf %ls%n", &a, &b, &x, &d, w, &n); printf("num r=%d %d %d %x %g n=%d ", r, a, b, x, d, n); pw("", w, (int)wcslen(w));
    memset(s, 0, sizeof s); errno = 0; r = swscanf(L"ab\xe4 cd", L"%s %2s", s, s2); printf("s r=%d e=%d [", r, en(errno)); for (char* p = s; *p; p++) printf("%02x ", (unsigned char)*p); printf("]\n");
    errno = 0; s[0] = 0; r = swscanf(L"ab\x20ac cd", L"%s %s", s, s2); printf("s-euro r=%d e=%d len=%zu\n", r, r<=0?en(errno):0, strlen(s));
    errno = 0; w[0] = 0; r = swscanf(L"\x100\x20ac q", L"%ls %lc%n", w, &wc, &n); printf("ls r=%d n=%d wc=%x ", r, n, (unsigned)wc); pw("", w, (int)wcslen(w));
    r = swscanf(L"xyz  ", L"%3c%c", s, s2); printf("c r=%d %.3s %d\n", r, s, s2[0]);
    wmemset(w, '#', 8); r = swscanf(L" \x3b1\x3b2", L"%2lc%n", w, &n); printf("lc r=%d n=%d ", r, n); pw("", w, 3);
    r = swscanf(L"abcba]-x", L"%l[abc]%l[]-]%s", w, w2, s); printf("set r=%d %s ", r, s); pw("", w, (int)wcslen(w)); pw("", w2, (int)wcslen(w2));
    r = swscanf(L"\x3b1\x3b2\x3b3|z", L"%l[\x3b1-\x3b3]|%l[^\x3b1-\x3b3]", w, w2); printf("range r=%d ", r); pw("", w, r>0?(int)wcslen(w):0); pw("", w2, r>1?(int)wcslen(w2):0);
    r = swscanf(L"abc", L"%[^\x100]", s); printf("negset r=%d %s\n", r, r>0?s:"");
    a = 0; r = swscanf(L"\xe4=5", L"\xe4=%d", &a); printf("lit r=%d a=%d\n", r, a);
    a = 0; r = swscanf(L"q=5", L"\x100=%d", &a); printf("litbad r=%d a=%d\n", r, a);
    printf("empty %d %d %d %d\n", swscanf(L"", L"%d", &a), swscanf(L"  ", L"%ls", w), swscanf(L"x", L"%d", &a), swscanf(L"", L"a"));
    a=b=0; r = swscanf(L"12345", L"%2d%*1d%d", &a, &b); printf("width r=%d %d %d\n", r, a, b);
    a=b=0; r = swscanf(L"1\x3000""2\xa0""3", L"%d%d%n", &a, &b, &n); printf("uspace r=%d %d %d\n", r, a, b);
    r = swscanf(L"ab\x3000""cd", L"%ls", w); printf("uspace-s r=%d len=%zu\n", r, wcslen(w));
    a = 0; r = swscanf(L"\xff11\x662 7", L"%d", &a); printf("udigit r=%d %d\n", r, a);
    a=0; r = swscanf(L"100% 5", L"100%% %d", &a); printf("pct r=%d %d\n", r, a);
    float fl=0; r = swscanf(L"infinityx 0x1p4", L"%f%s", &fl, s); printf("inf r=%d %g %s\n", r, fl, s);
    FILE* f = tmpfile(); fputs("42 w\xc3\xb6rd\nrest\n", f); rewind(f);
    r = fwscanf(f, L"%d %ls", &a, w); printf("fws r=%d %d o=%d pos=%ld ", r, a, fwide(f,0), ftell(f)); pw("", w, r>1?(int)wcslen(w):0);
    wint_t nx = fgetwc(f); printf("next %x\n", (unsigned)nx); fclose(f);
    f = mk("12 ab\xff"" 7"); errno=0; r = fwscanf(f, L"%d %ls %d", &a, w, &b); printf("fwsbad r=%d e=%d err=%d eof=%d pos=%ld\n", r, en(errno), ferror(f), feof(f), ftell(f)); fclose(f);
    f = mk("\xff"); errno=0; r = fwscanf(f, L"%d", &a); printf("fwsbad2 r=%d e=%d err=%d eof=%d\n", r, en(errno), ferror(f), feof(f)); fclose(f);
    f = mk("5x"); r = fwscanf(f, L"%dy", &a); printf("mism r=%d pos=%ld next=%x\n", r, ftell(f), (unsigned)fgetwc(f)); fclose(f);
  }
  /* %[ without l that ends with the input fails if nothing was assigned before it. */
  setlocale(LC_ALL, "C");
  const wchar_t* sets[] = {L"%[abc]%n", L"%3[abc]%n", L"%2[abc]%n", L"%*[abc]%n", L"%*l[abc]%n", L" %[abc]%n",
                           L"%*2c%[abc]%n"};
  for (int i = 0; i < 7; i++) {
    char s1[16] = "........";
    int n1 = -5, n2 = -5;
    int r = i == 3 || i == 4 ? swscanf(L"abc", sets[i], &n1) : swscanf(L"abc", sets[i], s1, &n2);
    printf("eof%d r=%d [%.3s] %d %d\n", i, r, s1, n1 < 0 ? n1 : n1 > 0, n2);
  }
  {
    char s1[16] = "", s2[16] = "";
    int n2 = -5;
    int r = swscanf(L"ab abc", L"%s %[abc]%n", s1, s2, &n2);
    printf("eof after r=%d [%s] [%s] %d\n", r, s1, s2, n2);
  }
  /* The _l variants accept the decimal point of the current locale and convert with that of theirs. */
  locale_t de = newlocale(LC_ALL_MASK, "de_DE.UTF-8", 0), cl = newlocale(LC_ALL_MASK, "C", 0);
  for (int g = 0; g < 2; g++) {
    setlocale(LC_ALL, g ? "de_DE.UTF-8" : "C");
    double v1 = -1, v2 = -1;
    int n1 = -5, n2 = -5;
    int r1 = swscanf_l(L"1,5", g ? cl : de, L"%lf%n", &v1, &n1);
    int r2 = swscanf_l(L"1.5", g ? cl : de, L"%lf%n", &v2, &n2);
    setlocale(LC_ALL, "C");
    printf("radix%d %d %g %d, %d %g %d\n", g, r1, v1, n1, r2, v2, n2);
  }
  return 0;
}
