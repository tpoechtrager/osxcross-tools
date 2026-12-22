// The character classes, case mapping and widths of the wide characters in the locales with multibyte code sets, as
// hashes of ___runetype, towupper, towlower, the isw functions and wcwidth for every character from 128 up to 0xffff
// (eucJP: 0x8fffff). The expected output, mb-classes.expected, is from macOS 26.
#include <locale.h>
#include <stdint.h>
#include <stdio.h>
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

static void run(const char* name, unsigned long lim)
{
  long alpha = 0, wide = 0;

  h = 1469598103934665603ull;
  printf("%s %s\n", name, setlocale(LC_ALL, name) ? "ok" : "no locale");

  for (unsigned long w = 128; w <= lim; w++) {
    wint_t c = (wint_t)w;
    unsigned m = 0;

    if (w > 255) /* macOS gives 0 for 128 to 255 here, while the isw functions use the table of the bytes */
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
