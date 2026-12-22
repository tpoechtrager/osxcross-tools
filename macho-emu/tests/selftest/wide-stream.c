/* Wide characters on streams: orientation, fgetwc, fputwc, ungetwc, fgetws, fputws, fgetwln, invalid and cut off
   sequences, and the locale of each call. The expected text is that of the program on macOS 26. */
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
static void dump(const char* tag, FILE* f) {
  long pos = ftell(f); unsigned char b[256]; size_t n;
  int o = fwide(f, 0);
  fflush(f); fseek(f, 0, SEEK_SET); n = fread(b, 1, sizeof b, f);
  printf("%s pos=%ld orient=%d bytes[", tag, pos, o);
  for (size_t i = 0; i < n; i++)
    if (b[i] >= 32 && b[i] < 127) putchar(b[i]); else printf("\\%02x", b[i]);
  printf("]\n");
}
static FILE* mk(const char* s) { FILE* f = tmpfile(); write(fileno(f), s, strlen(s)); lseek(fileno(f), 0, SEEK_SET); return f; }
static void rd(const char* tag, FILE* f, int k) {
  printf("%s:", tag);
  while (k--) {
    errno = 0; wint_t c = fgetwc(f);
    if (c == WEOF) printf(" WEOF(e=%d,eof=%d,err=%d,pos=%ld)", en(errno), feof(f), ferror(f), ftell(f));
    else printf(" %x", (unsigned)c);
  }
  printf("\n");
}
#define O(expr) do { f = tmpfile(); fputs("ab\nc\n", f); rewind(f); FILE* g = fdopen(dup(fileno(f)), "r+"); int before = fwide(g, 0); expr; printf("%-22s %d -> %d\n", #expr, before, fwide(g, 0)); fclose(g); fclose(f); } while (0)
int main(void) {
  FILE* f; char b[64]; wchar_t w[64]; size_t n; char* lp = 0;
  O((void)0); O(fgetc(g)); O(getc(g)); O(fgets(b, 8, g)); O(fread(b, 1, 1, g)); O(ungetc('x', g)); O(fputc('x', g)); O(putc('x', g));
  O(fputs("x", g)); O(fwrite("x", 1, 1, g)); O(fscanf(g, "%s", b)); O(fgetln(g, &n)); O(fseek(g, 0, 0)); O(fflush(g));
  O(fgetwc(g)); O(fputwc('x', g)); O(ungetwc('x', g)); O(fgetws(w, 8, g)); O(fputws(L"x", g)); O(fwscanf(g, L"%ls", w)); O(fgetwln(g, &n));
  O(fwide(g, 5)); O(fwide(g, -5)); O((fwide(g, 1), fwide(g, -1))); O((fwide(g, 1), fputc('x', g))); O((fwide(g, -1), fputwc('x', g)));
  O((fwide(g, 1), rewind(g))); O((fwide(g, 1), freopen("/dev/null", "r", g)));  O(getdelim(&lp, &n, '\n', g));
  f = tmpfile(); printf("wr %x\n", (fwide(f,1), 0)); errno=0; printf("fputc on wide: %d\n", fputc('A', f)); printf("fwprintf after: %d\n", fwprintf(f, L"B")); dump("mix", f); fclose(f);
  f = tmpfile(); fwide(f,-1); printf("fputwc on byte: %x\n", (unsigned)fputwc('A', f)); printf("fwprintf on byte: %d\n", fwprintf(f, L"B")); dump("mix2", f); fclose(f);
  for (int l = 0; l < 2; l++) {
    printf("== %s\n", setlocale(LC_ALL, l ? "en_US.UTF-8" : "C"));
    f = mk("a\xc3\xa4\xe2\x82\xac\xf0\x9f\x98\x80z"); rd("ok", f, l ? 7 : 13); fclose(f);
    f = mk("a\xff""b"); rd("bad", f, 4); printf("fgetc %d\n", (clearerr(f), fgetc(f))); rd("after", f, 2); fclose(f);
    f = mk("a\xc3""b"); rd("badcont", f, 3); printf("fgetc %d\n", (clearerr(f), fgetc(f))); rd("after", f, 2); fclose(f);
    f = mk("a\xc3"); printf("trunc %x", (unsigned)fgetwc(f)); printf(" %x\n", (unsigned)fgetwc(f)); fclose(f);
    f = tmpfile(); errno = 0; wint_t r = fputwc(0x20ac, f); printf("put %x e=%d err=%d ", (unsigned)r, r==WEOF?en(errno):0, ferror(f)); errno=0; r = putwc(0x100, f); printf("put %x e=%d ", (unsigned)r, r==WEOF?en(errno):0); errno=0; r = putwc(0xd800, f); printf("sur %x e=%d err=%d ", (unsigned)r, r==WEOF?en(errno):0, ferror(f)); dump("", f); fclose(f);
    f = tmpfile(); errno = 0; int q = fputws(L"ab\xe4", f); printf("fputws %d ", q); errno = 0; q = fputws(L"cd\x100""e", f); printf("fputws %d e=%d err=%d ", q, q<0?en(errno):0, ferror(f)); dump("", f); fclose(f);
    f = mk("x"); errno=0; r = fputwc('a', f); printf("ro put %x e=%d err=%d o=%d\n", (unsigned)r, en(errno), ferror(f), fwide(f,0)); fclose(f);
    f = fopen("/dev/null", "w"); errno=0; r = fgetwc(f); printf("wo get %x e=%d err=%d\n", (unsigned)r, en(errno), ferror(f)); fclose(f);
    /* ungetwc */
    f = mk("hello"); errno=0; printf("unget fresh %x", (unsigned)ungetwc('Q', f)); printf("\n"); rd("u", f, 2);
    printf("u %x %x %x", (unsigned)ungetwc(0xe4, f), (unsigned)ungetwc('1', f), (unsigned)ungetwc('2', f)); printf("\n"); rd("u", f, 4);
    errno=0; r = ungetwc(0x20ac, f); printf("u euro %x e=%d\n", (unsigned)r, r==WEOF?en(errno):0); printf("fgetc %d %d\n", fgetc(f), fgetc(f)); 
    printf("u weof %x\n", (unsigned)ungetwc(WEOF, f)); while (fgetwc(f) != WEOF); printf("u at eof %x eof=%d\n", (unsigned)ungetwc('z', f), feof(f)); rd("u", f, 2);
    int i, ok = 0; for (i = 0; i < 100; i++) ok += ungetwc(0x100 > 255 && !l ? 'k' : 'k', f) == 'k'; printf("many %d\n", ok); fclose(f);
    /* fgetws */
    f = mk("one\ntw\xc3\xb6\nlast");
    for (int k = 0; k < 6; k++) { for (int i = 0; i < 16; i++) w[i] = '#'; errno = 0; wchar_t* s = fgetws(w, k == 0 ? 3 : 16, f); if (!s) printf("fgetws NULL eof=%d err=%d\n", feof(f), ferror(f)); else pw("fgetws", w, (int)wcslen(w)); }
    rewind(f); w[0] = '#'; wchar_t* s = fgetws(w, 1, f); printf("n1 %d %x\n", s != 0, (unsigned)w[0]); errno = 0; s = fgetws(w, 0, f); printf("n0 %d e=%d\n", s != 0, en(errno)); fclose(f);
    f = mk("ab\xff""cd\n"); w[0]=w[1]=w[2]=w[3]='#'; errno=0; s = fgetws(w, 16, f); printf("fgetws bad %d e=%d err=%d\n", s != 0, en(errno), ferror(f)); fclose(f);
    /* fgetwln */
    f = mk("one\ntw\xc3\xb6\n\nlast");
    for (int k = 0; k < 5; k++) { errno = 0; s = fgetwln(f, &n); if (!s) printf("fgetwln NULL len=%zu eof=%d err=%d\n", n, feof(f), ferror(f)); else pw("fgetwln", s, (int)n); } fclose(f);
    f = mk("ab\xff""cd\nef\n"); errno=0; s = fgetwln(f, &n); printf("fgetwln bad %d e=%d err=%d\n", s != 0, s?0:en(errno), ferror(f)); if (s) pw("", s, (int)n); fclose(f);
  }
  /* locale change after orientation */
  setlocale(LC_ALL, "C"); f = tmpfile(); fwide(f, 1); setlocale(LC_ALL, "en_US.UTF-8"); printf("C->UTF put %x\n", (unsigned)fputwc(0x20ac, f)); dump("", f); fclose(f);
  setlocale(LC_ALL, "en_US.UTF-8"); f = tmpfile(); fwide(f, 1); fputwc(0xe4, f); setlocale(LC_ALL, "C"); printf("UTF->C put %x\n", (unsigned)fputwc(0xe4, f)); dump("", f); fclose(f);
  locale_t u = newlocale(LC_ALL_MASK, "en_US.UTF-8", 0), c = newlocale(LC_ALL_MASK, "C", 0);
  f = tmpfile(); printf("_l put %x %x\n", (unsigned)fputwc_l(0x20ac, f, u), (unsigned)putwc_l(0xe4, f, c)); dump("", f); fclose(f);
  /* A character cut off by EOF, and what fgetws and fgetwln do on such errors. */
  setlocale(LC_ALL, "en_US.UTF-8");
  const char* bad[] = {"a\xc3", "\xc3", "ab\xff" "cd\n", "ab\n\xff", "abcdefghij\xff" "k\n"};
  for (int i = 0; i < 5; i++) {
    static char sbuf[16];
    wmemset(w, '#', 15);
    w[15] = 0;
    f = mk(bad[i]);
    setvbuf(f, sbuf, _IOFBF, 4);
    for (int k = 0; k < 3; k++) {
      errno = 0;
      wint_t c1 = fgetwc(f);
      printf("cut%d fgetwc %x e=%d err=%d\n", i, (unsigned)c1, en(errno), ferror(f));
    }
    rewind(f);
    for (int k = 0; k < 2; k++) {
      errno = 0;
      wchar_t* p1 = fgetws(w, 14, f);
      printf("cut%d fgetws %d e=%d err=%d eof=%d pos=%ld %x %x %x\n", i, p1 != 0, en(errno), ferror(f), feof(f), ftell(f),
             (unsigned)w[0], (unsigned)w[1], (unsigned)w[2]);
    }
    rewind(f);
    for (int k = 0; k < 2; k++) {
      size_t len = 77;
      errno = 0;
      wchar_t* p1 = fgetwln(f, &len);
      printf("cut%d fgetwln %d len=%zu e=%d err=%d\n", i, p1 != 0, len, en(errno), ferror(f));
    }
    errno = 0;
    rewind(f);
    int r = fwscanf(f, L"%ls", w);
    printf("cut%d fwscanf %d e=%d err=%d\n", i, r, en(errno), ferror(f));
    fclose(f);
  }
  for (int k = -1; k < 2; k++) {
    f = mk("one\n");
    w[0] = '#';
    errno = 0;
    wchar_t* p1 = fgetws(w, k, f);
    printf("fgetws n=%d: %d e=%d w=%x o=%d\n", k, p1 != 0, en(errno), (unsigned)w[0], fwide(f, 0));
    fclose(f);
  }
  return 0;
}
