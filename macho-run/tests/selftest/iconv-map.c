// iconv (libc/locale/iconv.c): the complete mapping of every code set, both directions, as a checksum per direction, and how
// many of the decoded characters encode back to a code that decodes to them. iconv-map.expected has the values of
// macOS 26, except: the encoder of BIG5-HKSCS (broken there), BIG5 C87A, C87C and C8A4 (cut to 16 bits there), the
// encoders of ISO-8859-2 and -3 (words such as "gal." for long ranges there), and ISO-2022-JP, ISO-2022-KR and
// UTF-7, which were not compared as a whole.
#include <errno.h>
#include <iconv.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint64_t sum;
static long entries;

static void add(const char* s) {
  for (; *s; s++)
    sum = (sum ^ (unsigned char)*s) * 0x100000001b3ull;
  sum = (sum ^ '\n') * 0x100000001b3ull;
  entries++;
}

static void start(void) {
  sum = 0xcbf29ce484222325ull;
  entries = 0;
}

static iconv_t d, e;
static long back_ok, back_bad;

static char* put_hex(char* o, unsigned v, int digits) {
  for (int i = digits - 1; i >= 0; i--)
    *o++ = "0123456789ABCDEF"[v >> 4 * i & 15];
  return o;
}

static char* put_cp(char* o, unsigned v) {
  int digits = 1;

  while (digits < 8 && v >> 4 * digits)
    digits++;
  return put_hex(o, v, digits);
}

static size_t encode_cp(unsigned cp, unsigned char* out, size_t size, size_t* r) {
  unsigned char in[4] = {cp >> 24, cp >> 16, cp >> 8, cp};
  char *ip = (char*)in, *op = (char*)out;
  size_t il = 4, ol = size;

  iconv(e, 0, 0, 0, 0);
  *r = iconv(e, &ip, &il, &op, &ol);
  if (*r == (size_t)-1)
    return 0;
  iconv(e, 0, 0, &op, &ol);
  return size - ol;
}

/* The number of code points, 0 for EINVAL at the start, -1 for an error. */
static int decode_bytes(const unsigned char* in, size_t n, unsigned* cps, size_t* r, size_t* left) {
  unsigned char out[64];
  char *ip = (char*)in, *op = (char*)out;
  size_t il = n, ol = sizeof out;
  int count;

  iconv(d, 0, 0, 0, 0);
  *r = iconv(d, &ip, &il, &op, &ol);
  if (*r == (size_t)-1)
    return errno == EINVAL && op == (char*)out ? 0 : -1;
  *left = il;
  count = (int)((sizeof out - ol) / 4);
  for (int i = 0; i < count && i < 4; i++)
    cps[i] = (unsigned)out[4 * i] << 24 | out[4 * i + 1] << 16 | out[4 * i + 2] << 8 | out[4 * i + 3];
  return count;
}

static void decode_from(unsigned char* b, size_t len) {
  for (int c = 0; c < 256; c++) {
    unsigned cps[4];
    size_t r, left = 0, rr;
    char line[64], *o = line;
    int count;

    b[len] = (unsigned char)c;
    count = decode_bytes(b, len + 1, cps, &r, &left);
    if (count == 0) {
      /* of the four byte codes of GB18030 only the lead bytes 81 to 84, which reach up to U+FFFF */
      if (len < 3 && !(len == 2 && b[0] > 0x84 && b[1] >= 0x30 && b[1] <= 0x39))
        decode_from(b, len + 1);
      continue;
    }
    if (count < 0)
      continue;
    *o++ = 'D';
    *o++ = ' ';
    for (size_t i = 0; i <= len; i++)
      o = put_hex(o, b[i], 2);
    *o++ = ' ';
    for (int i = 0; i < count && i < 4; i++) {
      *o++ = '+';
      o = put_cp(o, cps[i]);
    }
    *o = 0;
    if (r)
      o += sprintf(o, " r%zu", r);
    if (left)
      sprintf(o, " left%zu", left);
    add(line);
    if (count == 1 && !r) {
      unsigned char code[16];
      unsigned again[4];
      size_t n = encode_cp(cps[0], code, sizeof code, &rr), r2, left2;

      if (n && decode_bytes(code, n, again, &r2, &left2) == 1 && again[0] == cps[0])
        back_ok++;
      else
        back_bad++;
    }
  }
}

static void encode_one(unsigned cp) {
  unsigned char out[32];
  size_t r, n = encode_cp(cp, out, sizeof out, &r);
  char line[96], *o = line;

  if (r == (size_t)-1)
    return;
  *o++ = 'E';
  *o++ = ' ';
  o = put_cp(o, cp);
  *o++ = ' ';
  for (size_t i = 0; i < n; i++)
    o = put_hex(o, out[i], 2);
  *o = 0;
  if (r)
    sprintf(o, " r%zu", r);
  add(line);
}

static void table(const char* name, int plane2) {
  unsigned char b[4];

  d = iconv_open("UTF-32BE", name);
  e = iconv_open(name, "UTF-32BE");
  if (d == (iconv_t)-1 || e == (iconv_t)-1) {
    printf("%s: cannot open\n", name);
    return;
  }
  back_ok = back_bad = 0;
  start();
  decode_from(b, 0);
  printf("%s decode %ld %016llx back %ld %ld\n", name, entries, (unsigned long long)sum, back_ok, back_bad);
  start();
  for (unsigned cp = 0; cp < 0x10000; cp++)
    if (cp < 0xd800 || cp > 0xdfff)
      encode_one(cp);
  encode_one(0x10000);
  encode_one(0x1f600);
  if (plane2)
    for (unsigned cp = 0x20000; cp < 0x30000; cp++)
      encode_one(cp);
  printf("%s encode %ld %016llx\n", name, entries, (unsigned long long)sum);
  fflush(stdout);
  iconv_close(d);
  iconv_close(e);
}

/* The stateful encodings: every character of the BMP that has a code, encoded and decoded again. */
static void stateful(const char* name) {
  long ok = 0, bad = 0;

  d = iconv_open("UTF-32BE", name);
  e = iconv_open(name, "UTF-32BE");
  if (d == (iconv_t)-1 || e == (iconv_t)-1) {
    printf("%s: cannot open\n", name);
    return;
  }
  start();
  for (unsigned cp = 0; cp < 0x10000; cp++) {
    unsigned char code[32];
    unsigned again[4];
    size_t r, r2, left, n;

    if (cp >= 0xd800 && cp <= 0xdfff)
      continue;
    n = encode_cp(cp, code, sizeof code, &r);
    if (!n)
      continue;
    encode_one(cp);
    if (decode_bytes(code, n, again, &r2, &left) == 1 && again[0] == cp)
      ok++;
    else
      bad++;
  }
  printf("%s encode %ld %016llx back %ld %ld\n", name, entries, (unsigned long long)sum, ok, bad);
  iconv_close(d);
  iconv_close(e);
}

int main(void) {
  static const char* const sets[] = {
    "ASCII",       "ISO-8859-1",  "ISO-8859-2",  "ISO-8859-3",  "ISO-8859-4",  "ISO-8859-5", "ISO-8859-6",
    "ISO-8859-7",  "ISO-8859-8",  "ISO-8859-9",  "ISO-8859-10", "ISO-8859-11", "ISO-8859-13", "ISO-8859-14",
    "ISO-8859-15", "ISO-8859-16", "CP1250",      "CP1251",      "CP1252",      "CP1253",     "CP1254",
    "CP1255",      "CP1256",      "CP1257",      "CP1258",      "KOI8-R",      "KOI8-U",     "CP437",
    "CP850",       "CP866",       "MACROMAN",    "EUC-JP",      "SHIFT_JIS",   "CP932",      "EUC-CN",
    "GBK",         "GB18030",     "BIG5",        "CP950",       "BIG5-HKSCS",  "EUC-KR",     "CP949",
  };

  for (size_t i = 0; i < sizeof sets / sizeof *sets; i++)
    table(sets[i], !strncmp(sets[i], "BIG5", 4));
  stateful("ISO-2022-JP");
  stateful("ISO-2022-KR");
  stateful("UTF-7");
  return 0;
}
