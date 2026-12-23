/* swprintf, vswprintf and fwprintf: conversions of wide output, the multibyte conversion of %s and of the stream,
   overflow and EILSEQ. The expected text is that of the program on FreeBSD 15.1, whose stdio Darwin's derives
   from. */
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
  fflush(f); fseek(f, 0, SEEK_SET); n = fread(b, 1, sizeof b, f);
  printf("%s pos=%ld bytes[", tag, pos);
  for (size_t i = 0; i < n; i++)
    if (b[i] >= 32 && b[i] < 127) putchar(b[i]); else printf("\\%02x", b[i]);
  printf("]\n");
}
static FILE* mk(const char* s) { FILE* f = tmpfile(); write(fileno(f), s, strlen(s)); lseek(fileno(f), 0, SEEK_SET); return f; }
static void sw(const char* tag, size_t n, const wchar_t* fmt, ...) {
  wchar_t b[128]; va_list ap; int r;
  for (int i = 0; i < 128; i++) b[i] = '#';
  b[127] = 0;
  errno = 0; va_start(ap, fmt); r = vswprintf(b, n, fmt, ap); va_end(ap);
  printf("%s r=%d e=%d ", tag, r, r < 0 ? en(errno) : 0);
  int len = 0; while (len < 20 && b[len] != 0 && !(b[len]=='#' && b[len+1]=='#')) len++;
  pw("", b, r >= 0 ? r : len);
}
int main(void) {
  for (int l = 0; l < 2; l++) {
    printf("== %s\n", setlocale(LC_ALL, l ? "en_US.UTF-8" : "C"));
    sw("lit", 64, L"abc %d|%5ls|%-5s|", 42, L"wx", "ab");
    sw("hi-lit", 64, L"a\xe4\x20ac|");
    sw("ls", 64, L"%ls|%.2ls|%6.3S|", L"\xe4\x100z", L"\x20ac\x20acq", L"pqrs");
    sw("s", 64, L"%s|%.2s|%5s|", "\xc3\xa4z", "\xc3\xa4\xc3\xb6q", "\xc3\xa4");
    sw("badS", 64, L"ab%s|", "\xff\xfe");
    sw("c", 64, L"%c%c|%lc|%C|%3c|%-3lc|", 'A', 0xe4, (wint_t)0x20ac, (wint_t)0x100, 'x', (wint_t)0xe4);
    sw("c0", 64, L"a%lcb%cz", (wint_t)0, 0);
    sw("flags", 64, L"%05s|%05ls|%03c|%05q|%y|", "ab", L"cd", 'e');
    sw("unk", 64, L"%3\xe4|%");
    sw("num", 64, L"%+08.3f|%x|%#o|%e|%g|%a|%p|", 3.14159, 255, 8, 12345.678, 0.0001, 1.0, (void*)0x1234);
    sw("star", 64, L"%*d|%-*.*ls|", 6, 7, 8, 2, L"abc");
    sw("pos", 64, L"%2$ls %1$d", 5, L"five");
    int cnt = -1; sw("n", 64, L"\x100\x100%nz", &cnt); printf("cnt=%d\n", cnt);
    sw("fit", 4, L"abc"); sw("over", 4, L"abcd"); sw("over2", 4, L"ab%d", 12345); sw("n1", 1, L""); sw("n1x", 1, L"a"); sw("n0", 0, L"");
    sw("overS", 4, L"%ls", L"\x100\x101\x102\x103\x104");
    sw("surr", 64, L"a%lc|", (wint_t)0xd800);
    sw("surrlit", 64, L"a\xd800|");
    sw("nullls", 64, L"%ls|%s|", (wchar_t*)0, (char*)0);
    FILE* f;
    int r;
    f = tmpfile(); errno = 0; r = fwprintf(f, L"x\xe4|%ls|%s|%d", L"\x20ac", "\xc3\xa4", 7); printf("fw r=%d e=%d err=%d ", r, r<0?en(errno):0, ferror(f)); dump("", f); fclose(f);
    f = tmpfile(); errno = 0; r = fwprintf(f, L"ab%d\x100zz%d", 1, 2); printf("fwbad r=%d e=%d err=%d ", r, r<0?en(errno):0, ferror(f)); dump("", f); fclose(f);
    f = tmpfile(); errno = 0; r = fwprintf(f, L"ab%s|", "\xff\xff"); printf("fwbads r=%d e=%d err=%d ", r, r<0?en(errno):0, ferror(f)); dump("", f); fclose(f);
    f = tmpfile(); errno = 0; r = fprintf(f, "ab%ls|", L"\x100"); printf("fbad r=%d e=%d ", r, r<0?en(errno):0); dump("", f); fclose(f);
    f = mk("x"); errno = 0; r = fwprintf(f, L"abc"); printf("ro r=%d e=%d err=%d\n", r, r<0?en(errno):0, ferror(f)); fclose(f);
  }
  return 0;
}
