//--- mb-classes.c
// The character classes, case mapping and widths of the wide characters in the locales with multibyte code sets, as
// hashes of ___runetype, towupper, towlower, the isw functions and wcwidth for every character from 128 up to 0xffff
// (eucJP: 0x8fffff) and for the four byte characters of GB18030 up to the lead byte 0x84. The expected output,
// mb-classes.expected, was computed by a second program, not by the emulator or tools/gen-cjk-data.py: SJIS from
// Python's cp932 codec and Unicode data, the others from the mklocale sources of FreeBSD releng/10.4.
#include <locale.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>

extern unsigned long ___runetype(int);

static uint64_t h;
static void mix(uint64_t v)
{
  for (int i = 0; i < 8; i++) {
    h ^= (v >> (8 * i)) & 0xff;
    h *= 1099511628211ull;
  }
}

static long alpha, wide;

static void one(unsigned long w)
{
  wint_t c = (wint_t)w;
  unsigned m = 0;

  mix(___runetype((int)w));
  mix(towupper(c));
  mix(towlower(c));
  mix(wcwidth((wchar_t)w));
  m |= iswalnum(c) | iswalpha(c) << 1 | iswblank(c) << 2 | iswcntrl(c) << 3 | iswdigit(c) << 4 | iswgraph(c) << 5 |
       iswlower(c) << 6 | iswprint(c) << 7 | iswpunct(c) << 8 | iswspace(c) << 9 | iswupper(c) << 10 | iswxdigit(c) << 11;
  mix(m);
  alpha += iswalpha(c) != 0;
  wide += wcwidth((wchar_t)w) == 2;
}

static void run(const char* name, unsigned long lim)
{
  h = 1469598103934665603ull;
  alpha = wide = 0;
  printf("%s %s\n", name, setlocale(LC_ALL, name) ? "ok" : "no locale");

  for (unsigned long w = 128; w <= lim; w++)
    one(w);
  // GB18030: four bytes are one number, the top bit of the lead byte cleared
  if (strstr(name, "GB18030"))
    for (unsigned long b = 0; b < 4 * 10 * 126 * 10; b++)
      one((1 + b / 12600) << 24 | (0x30 + b / 1260 % 10) << 16 | (0x81 + b / 10 % 126) << 8 | (0x30 + b % 10));

  printf("  hash %016llx alpha %ld wide %ld\n", (unsigned long long)h, alpha, wide);
}

int main(void)
{
  run("ja_JP.eucJP", 0x8fffff);
  run("ja_JP.SJIS", 0xffff);
  run("zh_CN.GBK", 0xffff);
  run("zh_CN.GB18030", 0xffff);
  run("zh_CN.eucCN", 0xffff);
  run("zh_CN.GB2312", 0xffff);
  run("zh_TW.Big5", 0xffff);
  run("ko_KR.eucKR", 0xffff);
  run("ko_KR.CP949", 0xffff);
  return 0;
}
//--- mb-classes.expected
ja_JP.eucJP ok
  hash a24b73f74089d6af alpha 6689 wide 6877
ja_JP.SJIS ok
  hash e7de61301b793429 alpha 7518 wide 7724
zh_CN.GBK ok
  hash 9482c078783d27d6 alpha 21380 wide 23940
zh_CN.GB18030 ok
  hash f26c510f57b47651 alpha 42970 wide 41753
zh_CN.eucCN ok
  hash c00beb762ef62bbd alpha 7097 wide 7407
zh_CN.GB2312 ok
  hash c00beb762ef62bbd alpha 7097 wide 7407
zh_TW.Big5 ok
  hash e3102f26828350a3 alpha 13267 wide 13835
ko_KR.eucKR ok
  hash e90d2c5710deea07 alpha 7667 wide 8389
ko_KR.CP949 ok
  hash a133db9dba154766 alpha 16489 wide 32768
