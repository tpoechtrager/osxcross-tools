//--- wide-locale.c
/* The *_l variants of the wide functions. The expected text is that of the program on FreeBSD 15.1. vswprintf_l and
   swprintf_l run with a UTF-8 global locale, where FreeBSD does not mix in the global one. */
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
static void pw(const char* tag, const wchar_t* w, int n) {
  printf("%s [", tag);
  for (int i = 0; i < n; i++)
    if (w[i] >= 32 && w[i] < 127) putchar((int)w[i]); else printf("\\%x", (unsigned)w[i]);
  printf("]\n");
}
static void dump(const char* tag, FILE* f) {
  long pos = ftell(f); unsigned char b[256]; size_t n;
  int o = fwide(f, 0);
  fflush(f); fseek(f, 0, SEEK_SET); n = fread(b, 1, sizeof b, f);
  printf("%s pos=%ld orient=%d bytes[", tag, pos, o);
  for (size_t i = 0; i < n; i++)
    if (b[i] >= 32 && b[i] < 127) putchar(b[i]); else printf("\\%02x", b[i]);
  printf("]\n");
}
static int vw(wchar_t* b, const wchar_t* f, ...) { va_list ap; va_start(ap, f); int r = vswprintf_l(b, 64, newlocale(LC_ALL_MASK, "en_US.UTF-8", 0), f, ap); va_end(ap); return r; }
static int vs(const wchar_t* s, const wchar_t* f, ...) { va_list ap; va_start(ap, f); int r = vswscanf(s, f, ap); va_end(ap); return r; }
static int vfs(FILE* g, const wchar_t* f, ...) { va_list ap; va_start(ap, f); int r = vfwscanf(g, f, ap); va_end(ap); return r; }
static int vfp(FILE* g, const wchar_t* f, ...) { va_list ap; va_start(ap, f); int r = vfwprintf(g, f, ap); va_end(ap); return r; }
int main(void) {
  locale_t u = newlocale(LC_ALL_MASK, "en_US.UTF-8", 0);
  wchar_t b[64], w[64], *s; int r, v; size_t n;
  setlocale(LC_ALL, "en_US.UTF-8"); r = vw(b, L"%ls%s", L"\x20ac", "\xc3\xa4"); printf("%d ", r); pw("vswprintf_l", b, r > 0 ? r : 0);
  r = swprintf_l(b, 64, u, L"%s", "\xc3\xa4"); printf("%d ", r); pw("swprintf_l", b, r > 0 ? r : 0);
  setlocale(LC_ALL, "C"); r = swprintf_l(b, 64, NULL, L"%s", "ab"); printf("%d ", r); pw("swprintf_l C", b, r > 0 ? r : 0);
  setlocale(LC_ALL, "en_US.UTF-8");
  r = swscanf_l(L"\x20ac 4", u, L"%s %d", (char*)b, &v); printf("swscanf_l %d %zu %d\n", r, strlen((char*)b), v);
  printf("vswscanf %d %d\n", vs(L"9", L"%d", &v), v);
  FILE* f = tmpfile();
  printf("fwprintf_l %d\n", fwprintf_l(f, u, L"%ls 7 x\n", L"\xe4"));
  printf("vfwprintf %d\n", vfp(f, L"%d\n", 3)); rewind(f);
  r = fwscanf_l(f, u, L"%ls %d", w, &v); printf("fwscanf_l %d %d ", r, v); pw("", w, (int)wcslen(w));
  printf("vfwscanf %d\n", vfs(f, L"%ls", w));
  rewind(f); s = fgetws_l(w, 64, f, u); pw("fgetws_l", s, (int)wcslen(s));
  rewind(f); printf("getwc_l %x\n", (unsigned)getwc_l(f, u)); printf("ungetwc_l %x\n", (unsigned)ungetwc_l(0x20ac, f, u)); printf("fgetwc_l %x\n", (unsigned)fgetwc_l(f, u));
#ifdef __APPLE__
  rewind(f); s = fgetwln_l(f, &n, u);
#else
  rewind(f); s = fgetwln(f, &n);
#endif
  pw("fgetwln_l", s, (int)n);
  fseek(f, 0, SEEK_END); printf("fputws_l %d\n", fputws_l(L"\x20ac", f, u)); dump("", f);
  fflush(stdout); wprintf_l(u, L"wprintf_l %lc\n", (wint_t)0x20ac);
  return 0;
}
//--- wide-locale.expected
2 vswprintf_l [\20ac\e4]
1 swprintf_l [\e4]
2 swprintf_l C [ab]
swscanf_l 2 3 4
vswscanf 1 9
fwprintf_l 6
vfwprintf 2
fwscanf_l 2 7  [\e4]
vfwscanf 1
fgetws_l [\e4 7 x\a]
getwc_l e4
ungetwc_l 20ac
fgetwc_l 20ac
fgetwln_l [\e4 7 x\a]
fputws_l 0
 pos=12 orient=1 bytes[\c3\a4 7 x\0a3\0a\e2\82\ac]
wprintf_l €
