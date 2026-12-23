/* open_wmemstream, fmemopen and the wide functions on stdout and stdin. The expected text is that of the program
   on FreeBSD 15.1. */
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

/* Not declared by the macOS 10.12 SDK, which i386 builds with */
FILE* open_wmemstream(wchar_t**, size_t*);
FILE* fmemopen(void*, size_t, const char*);

int main(void) {
  for (int l = 0; l < 2; l++) {
    printf("== %s\n", setlocale(LC_ALL, l ? "en_US.UTF-8" : "C"));
    wchar_t* b = (void*)1; size_t n = 99; int r; wint_t c;
    FILE* f = open_wmemstream(&b, &n);
    printf("open n=%zu o=%d b0=%x\n", n, fwide(f, 0), b ? (unsigned)b[0] : 7u);
    fwprintf(f, L"hello %d \xe4", 5); printf("before flush n=%zu\n", n); fflush(f); printf("n=%zu ", n); pw("", b, (int)n + 1);
    r = fseek(f, 2, SEEK_SET); printf("seek %d tell %ld n=%zu\n", r, ftell(f), n); fputwc('X', f); fflush(f); printf("n=%zu ", n); pw("", b, (int)n + 1);
    r = fseek(f, 0, SEEK_END); printf("end %d tell %ld\n", r, ftell(f)); r = fseek(f, 3, SEEK_CUR); printf("gap %d tell %ld\n", r, ftell(f)); fflush(f); printf("n=%zu\n", n);
    fputws(L"Y", f); fflush(f); printf("n=%zu ", n); pw("", b, (int)n + 1);
    errno = 0; r = fseek(f, -100, SEEK_SET); printf("neg %d e=%d\n", r, en(errno));
    errno = 0; c = fputwc(0x100, f); r = fflush(f); printf("w100 %x e=%d fl=%d err=%d n=%zu\n", (unsigned)c, c==WEOF||r?en(errno):0, r, ferror(f), n); clearerr(f);
    errno = 0; c = fgetwc(f); printf("read %x e=%d\n", (unsigned)c, en(errno)); clearerr(f);
    int q = fputs("b\xc3\xa4z", f); r = fflush(f); printf("bytes %d %d n=%zu ", q, r, n); pw("", b, (int)n + 1);
    r = fclose(f); printf("close %d n=%zu\n", r, n); free(b);
    errno = 0; f = open_wmemstream(0, &n); printf("null %d e=%d\n", f != 0, en(errno));
    f = open_wmemstream(&b, &n); for (int i = 0; i < 5000; i++) fputwc('a' + i % 26, f); fclose(f); printf("big n=%zu %x %x %x\n", n, (unsigned)b[0], (unsigned)b[4999], (unsigned)b[5000]); free(b);
    f = fmemopen(0, 64, "w+"); printf("fmem %d ", fwprintf(f, L"ab%d\xe4", 1)); rewind(f); printf("%x %x\n", (unsigned)fgetwc(f), (unsigned)fgetwc(f)); fclose(f);
  }
  /* stdio on the standard streams */
  setlocale(LC_ALL, "en_US.UTF-8");
  fflush(stdout);
  FILE* in = tmpfile(); /* stdin of getwchar and wscanf */
  fputs("A\xc3\xa4 12 word Z", in);
  rewind(in);
  dup2(fileno(in), 0);
  wprintf(L"wprintf %d %ls %lc\n", 1, L"\xe4\x20ac", (wint_t)0xf6);
  printf("byte after wide\n");
  putwchar(L'P'); putwchar_l(L'\n', LC_GLOBAL_LOCALE);
  fputws(L"fputws line\n", stdout);
  putwc(L'Q', stdout); fputwc(L'\n', stdout);
  wint_t c1 = getwchar(), c2 = getwc(stdin); int v = 0; wchar_t w[32];
  int r = wscanf(L"%d %ls", &v, w);
  wprintf(L"stdin %x %x r=%d v=%d %ls %x\n", (unsigned)c1, (unsigned)c2, r, v, r > 1 ? w : L"", (unsigned)getwchar_l(LC_GLOBAL_LOCALE));
  return 0;
}
