// mbrtowc and wcrtomb in the locales with multibyte code sets: every byte, every pair, 3 and 4 byte sequences with
// chosen bytes, split sequences, and the wide characters up to 0x30000 and 300000 more, summed up as hashes and
// counts. The expected output, mb-codesets.expected, is from macOS 26.
#include <errno.h>
#include <locale.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static uint64_t h = 1469598103934665603ull;
static void mix(uint64_t v) { for (int i = 0; i < 8; i++) { h ^= (v >> (8 * i)) & 0xff; h *= 1099511628211ull; } }

static long cnt[8];
static void dec(const unsigned char *s, size_t n, uint64_t key)
{
  mbstate_t st; memset(&st, 0, sizeof st); wchar_t wc = 0x5a5a5a5a; errno = 0;
  size_t r = mbrtowc(&wc, (const char *)s, n, &st);
  uint64_t res = r == (size_t)-1 ? 0xfff1 : r == (size_t)-2 ? 0xfff2 : r;
  if (res < 8) cnt[res]++;
  mix(key); mix(res); mix(res < 8 && res ? (uint64_t)(uint32_t)wc : 0);
}

static void run(const char *name)
{
  h = 1469598103934665603ull;
  memset(cnt, 0, sizeof cnt);
  printf("%s MB_CUR_MAX %d\n", setlocale(LC_ALL, name) ? name : "(no locale)", (int)MB_CUR_MAX);
  unsigned char b[4];
  for (int a = 0; a < 256; a++) { b[0] = a; dec(b, 1, a); }
  printf("1 byte: h %016llx r0 %ld r1 %ld\n", (unsigned long long)h, cnt[0], cnt[1]); h = 1469598103934665603ull; memset(cnt, 0, sizeof cnt);
  for (int a = 0; a < 256; a++) for (int c = 0; c < 256; c++) { b[0] = a; b[1] = c; dec(b, 2, a << 8 | c); }
  printf("2 bytes: h %016llx r1 %ld r2 %ld\n", (unsigned long long)h, cnt[1], cnt[2]); h = 1469598103934665603ull; memset(cnt, 0, sizeof cnt);
  const unsigned char t3[] = {0x00, 0x30, 0x41, 0x7f, 0x80, 0xa1, 0xfe, 0xff};
  for (int a = 0; a < 256; a++) for (int c = 0; c < 256; c++) for (unsigned k = 0; k < sizeof t3; k++) { b[0] = a; b[1] = c; b[2] = t3[k]; dec(b, 3, ((uint64_t)a << 16) | c << 8 | t3[k]); }
  printf("3 bytes: h %016llx r1 %ld r2 %ld r3 %ld\n", (unsigned long long)h, cnt[1], cnt[2], cnt[3]); h = 1469598103934665603ull; memset(cnt, 0, sizeof cnt);
  const unsigned char t3b[] = {0x00, 0x20, 0x30, 0x39, 0x40, 0x7e, 0x7f, 0x80, 0x81, 0x9f, 0xa1, 0xb0, 0xc0, 0xe0, 0xfe, 0xff};
  const unsigned char t4[] = {0x00, 0x30, 0x31, 0x39, 0x40, 0x7e, 0x80, 0xa1, 0xfe, 0xff};
  for (int a = 0; a < 256; a++) for (unsigned c = 0; c < sizeof t4; c++) for (unsigned d = 0; d < sizeof t3b; d++) for (unsigned e = 0; e < sizeof t4; e++) { b[0] = a; b[1] = t4[c]; b[2] = t3b[d]; b[3] = t4[e]; dec(b, 4, ((uint64_t)a << 24) | t4[c] << 16 | t3b[d] << 8 | t4[e]); }
  printf("4 bytes: h %016llx r1 %ld r2 %ld r3 %ld r4 %ld\n", (unsigned long long)h, cnt[1], cnt[2], cnt[3], cnt[4]); h = 1469598103934665603ull; memset(cnt, 0, sizeof cnt);
  // shorter input: incomplete sequences
  for (int a = 0; a < 256; a++) for (int c = 0; c < 256; c++) { b[0] = a; b[1] = c; b[2] = 0; mbstate_t st; memset(&st, 0, sizeof st); wchar_t wc = 0; size_t r1 = mbrtowc(&wc, (char *)b, 1, &st); size_t r2 = r1 == (size_t)-2 ? mbrtowc(&wc, (char *)b + 1, 1, &st) : 0; mix(r1); mix(r2); mix(r2 == 1 || r2 == 2 ? (uint32_t)wc : 0); }
  printf("split: h %016llx\n", (unsigned long long)h); h = 1469598103934665603ull;
  long ok[8] = {0};
  for (uint32_t w = 0; w < 0x30000; w++) { char o[16]; mbstate_t st; memset(&st, 0, sizeof st); size_t r = wcrtomb(o, (wchar_t)w, &st); mix(w); mix(r); if (r != (size_t)-1) { ok[r < 8 ? r : 7]++; for (size_t i = 0; i < r; i++) mix((unsigned char)o[i]); } }
  uint32_t x = 12345;
  for (int i = 0; i < 300000; i++) { x = x * 1664525u + 1013904223u; uint32_t w = (i & 1) ? x : (x & 0xffffff); if (i % 3 == 0) w |= 0x80000000u; char o[16]; mbstate_t st; memset(&st, 0, sizeof st); size_t r = wcrtomb(o, (wchar_t)w, &st); mix(w); mix(r); if (r != (size_t)-1) { ok[r < 8 ? r : 7]++; for (size_t i2 = 0; i2 < r; i2++) mix((unsigned char)o[i2]); } }
  printf("wcrtomb: h %016llx ok1 %ld ok2 %ld ok3 %ld ok4 %ld\n", (unsigned long long)h, ok[1], ok[2], ok[3], ok[4]);
}

int main(void)
{
  const char *names[] = {"C", "en_US.UTF-8", "ja_JP.eucJP", "ja_JP.SJIS", "zh_CN.GBK", "zh_CN.GB18030", "zh_CN.eucCN", "zh_CN.GB2312", "zh_TW.Big5", "ko_KR.eucKR", "ko_KR.CP949", "zh_HK.Big5HKSCS"};

  for (unsigned i = 0; i < sizeof names / sizeof *names; i++)
    run(names[i]);

  return 0;
}
