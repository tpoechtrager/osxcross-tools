// UTF-8-MAC (libc/locale/iconv.c): every character of the basic plane to it and back, as a checksum, and single
// calls of iconv with combining marks, Hangul, invalid and cut input, split sequences and small output buffers.
// The expected output, iconv-utf8mac.expected, is from macOS 27. Characters above U+FFFF, which macOS 27
// truncates, are checked against Unicode 3.2 and not printed.
#include <errno.h>
#include <iconv.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// in, len: the input. ops: c<n> converts with n bytes of output, +<hex> appends input, r<n> resets with n bytes of
// output, R without an output buffer.
static const struct {
  const char *to, *from, *in;
  int len;
  const char* ops;
} cases[] = {
  {"UTF-8-MAC", "UTF-8", "\xc3\xa9", 2, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xc3\xa9", 2, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xe1\xba\xa5", 3, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xe1\xba\xa5", 3, "c99"},
  {"UTF-8-MAC", "UTF-8", "\x61\xcc\x81\xcc\xa3", 5, "c99"},
  {"UTF-8", "UTF-8-MAC", "\x61\xcc\x81\xcc\xa3", 5, "c99"},
  {"UTF-8-MAC", "UTF-8", "\x61\xcc\xa3\xcc\x81", 5, "c99"},
  {"UTF-8", "UTF-8-MAC", "\x61\xcc\xa3\xcc\x81", 5, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xe1\xba\xa1\xcc\x81", 5, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xe1\xba\xa1\xcc\x81", 5, "c99"},
  {"UTF-8-MAC", "UTF-8", "\x61\xcc\x82\xcc\x81", 5, "c99"},
  {"UTF-8", "UTF-8-MAC", "\x61\xcc\x82\xcc\x81", 5, "c99"},
  {"UTF-8-MAC", "UTF-8", "\x65\xcc\xa7\xcc\x81", 5, "c99"},
  {"UTF-8", "UTF-8-MAC", "\x65\xcc\xa7\xcc\x81", 5, "c99"},
  {"UTF-8-MAC", "UTF-8", "\x65\xcc\x81\xcc\xa7", 5, "c99"},
  {"UTF-8", "UTF-8-MAC", "\x65\xcc\x81\xcc\xa7", 5, "c99"},
  {"UTF-8-MAC", "UTF-8", "\x41\xcc\x96\xcc\x80", 5, "c99"},
  {"UTF-8", "UTF-8-MAC", "\x41\xcc\x96\xcc\x80", 5, "c99"},
  {"UTF-8-MAC", "UTF-8", "\x61\xcd\x8f\xcc\x81", 5, "c99"},
  {"UTF-8", "UTF-8-MAC", "\x61\xcd\x8f\xcc\x81", 5, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xcc\x81\x61", 3, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xcc\x81\x61", 3, "c99"},
  {"UTF-8-MAC", "UTF-8", "\x3d\xcc\xb8", 3, "c99"},
  {"UTF-8", "UTF-8-MAC", "\x3d\xcc\xb8", 3, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xe2\x89\xa0", 3, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xe2\x89\xa0", 3, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xe2\x84\xab", 3, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xe2\x84\xab", 3, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xe2\x84\xa6", 3, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xe2\x84\xa6", 3, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xef\xa8\x90", 3, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xef\xa8\x90", 3, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xef\xac\xac", 3, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xef\xac\xac", 3, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xcd\x80", 2, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xcd\x80", 2, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xcd\x84", 2, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xcd\x84", 2, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xe0\xa5\x98", 3, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xe0\xa5\x98", 3, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xe0\xa4\x95\xe0\xa4\xbc", 6, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xe0\xa4\x95\xe0\xa4\xbc", 6, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xe0\xa4\xa8\xe0\xa4\xbc", 6, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xe0\xa4\xa8\xe0\xa4\xbc", 6, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xe1\xac\x86", 3, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xe1\xac\x86", 3, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xe1\xac\x85\xe1\xac\xb5", 6, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xe1\xac\x85\xe1\xac\xb5", 6, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xe3\x81\x8c", 3, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xe3\x81\x8c", 3, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xe3\x81\x86\xe3\x82\x99", 6, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xe3\x81\x86\xe3\x82\x99", 6, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xea\xb0\x80", 3, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xea\xb0\x80", 3, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xed\x9e\xa3", 3, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xed\x9e\xa3", 3, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xe1\x84\x80\xe1\x85\xa1\xe1\x86\xa8", 9, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xe1\x84\x80\xe1\x85\xa1\xe1\x86\xa8", 9, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xea\xb0\x80\xe1\x86\xa8", 6, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xea\xb0\x80\xe1\x86\xa8", 6, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xe1\x84\x80\xe1\x86\xa8", 6, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xe1\x84\x80\xe1\x86\xa8", 6, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xe1\x84\x80\xe1\x85\xa1\xe1\x86\xa7", 9, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xe1\x84\x80\xe1\x85\xa1\xe1\x86\xa7", 9, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xe1\x84\x93\xe1\x85\xa1", 6, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xe1\x84\x93\xe1\x85\xa1", 6, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xe1\x84\x80\xcc\x81\xe1\x85\xa1", 8, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xe1\x84\x80\xcc\x81\xe1\x85\xa1", 8, "c99"},
  {"UTF-8", "UTF-8-MAC", "\x61\xef\xbb\xbf", 4, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xef\xbf\xbe", 3, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xef\xbf\xbe", 3, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xef\xbf\xbf", 3, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xef\xbf\xbf", 3, "c99"},
  {"UTF-8-MAC", "UTF-8", "\x00\xcc\x81", 3, "c99"},
  {"UTF-8", "UTF-8-MAC", "\x00\xcc\x81", 3, "c99"},
  {"UTF-16LE", "UTF-8-MAC", "\x65\xcc\x81\x41", 4, "c99"},
  {"ISO-8859-1", "UTF-8-MAC", "\x65\xcc\x81\x41", 4, "c99"},
  {"ASCII//TRANSLIT", "UTF-8-MAC", "\x65\xcc\x81\x41", 4, "c99"},
  {"UTF-8-MAC", "UTF-8-MAC", "\x65\xcc\x81\x41", 4, "c99"},
  {"UTF-8-MAC", "ISO-8859-1", "\xe9", 1, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xff", 1, "c99"},
  {"UTF-8//IGNORE", "UTF-8-MAC", "\xff", 1, "c99"},
  {"UTF-8", "UTF-8-MAC//IGNORE", "\xff", 1, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xff", 1, "c99"},
  {"UTF-8", "UTF-8-MAC", "\x80", 1, "c99"},
  {"UTF-8//IGNORE", "UTF-8-MAC", "\x80", 1, "c99"},
  {"UTF-8", "UTF-8-MAC//IGNORE", "\x80", 1, "c99"},
  {"UTF-8-MAC", "UTF-8", "\x80", 1, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xc0\xaf", 2, "c99"},
  {"UTF-8//IGNORE", "UTF-8-MAC", "\xc0\xaf", 2, "c99"},
  {"UTF-8", "UTF-8-MAC//IGNORE", "\xc0\xaf", 2, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xc0\xaf", 2, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xc2", 1, "c99"},
  {"UTF-8//IGNORE", "UTF-8-MAC", "\xc2", 1, "c99"},
  {"UTF-8", "UTF-8-MAC//IGNORE", "\xc2", 1, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xc2", 1, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xc2\x41", 2, "c99"},
  {"UTF-8//IGNORE", "UTF-8-MAC", "\xc2\x41", 2, "c99"},
  {"UTF-8", "UTF-8-MAC//IGNORE", "\xc2\x41", 2, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xc2\x41", 2, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xe0\x41", 2, "c99"},
  {"UTF-8//IGNORE", "UTF-8-MAC", "\xe0\x41", 2, "c99"},
  {"UTF-8", "UTF-8-MAC//IGNORE", "\xe0\x41", 2, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xe0\x80\x80", 3, "c99"},
  {"UTF-8//IGNORE", "UTF-8-MAC", "\xe0\x80\x80", 3, "c99"},
  {"UTF-8", "UTF-8-MAC//IGNORE", "\xe0\x80\x80", 3, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xe0\x80\x80", 3, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xed\xa0\x80", 3, "c99"},
  {"UTF-8//IGNORE", "UTF-8-MAC", "\xed\xa0\x80", 3, "c99"},
  {"UTF-8", "UTF-8-MAC//IGNORE", "\xed\xa0\x80", 3, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xed\xa0\x80", 3, "c99"},
  {"UTF-8", "UTF-8-MAC", "\xf8\x80\x80\x80\x80", 5, "c99"},
  {"UTF-8//IGNORE", "UTF-8-MAC", "\xf8\x80\x80\x80\x80", 5, "c99"},
  {"UTF-8", "UTF-8-MAC//IGNORE", "\xf8\x80\x80\x80\x80", 5, "c99"},
  {"UTF-8-MAC", "UTF-8", "\xf8\x80\x80\x80\x80", 5, "c99"},
  {"UTF-8", "UTF-8-MAC", "\x61\x62\xff", 3, "c99"},
  {"UTF-8//IGNORE", "UTF-8-MAC", "\x61\x62\xff", 3, "c99"},
  {"UTF-8", "UTF-8-MAC//IGNORE", "\x61\x62\xff", 3, "c99"},
  {"UTF-8-MAC", "UTF-8", "\x61\x62\xff", 3, "c99"},
  {"UTF-8", "UTF-8-MAC", "\x61\x62\xc3", 3, "c99"},
  {"UTF-8//IGNORE", "UTF-8-MAC", "\x61\x62\xc3", 3, "c99"},
  {"UTF-8", "UTF-8-MAC//IGNORE", "\x61\x62\xc3", 3, "c99"},
  {"UTF-8-MAC", "UTF-8", "\x61\x62\xc3", 3, "c99"},
  {"UTF-8", "UTF-8-MAC", "\x65\xcc", 2, "c99"},
  {"UTF-8//IGNORE", "UTF-8-MAC", "\x65\xcc", 2, "c99"},
  {"UTF-8", "UTF-8-MAC//IGNORE", "\x65\xcc", 2, "c99"},
  {"UTF-8-MAC", "UTF-8", "\x65\xcc", 2, "c99"},
  {"UTF-8", "UTF-8-MAC", "\x65\xcc\x81\xc3", 4, "c99"},
  {"UTF-8//IGNORE", "UTF-8-MAC", "\x65\xcc\x81\xc3", 4, "c99"},
  {"UTF-8", "UTF-8-MAC//IGNORE", "\x65\xcc\x81\xc3", 4, "c99"},
  {"UTF-8-MAC", "UTF-8", "\x65\xcc\x81\xc3", 4, "c99"},
  {"UTF-8", "UTF-8-MAC", "\x65\xcc\x81\xff", 4, "c99"},
  {"UTF-8//IGNORE", "UTF-8-MAC", "\x65\xcc\x81\xff", 4, "c99"},
  {"UTF-8", "UTF-8-MAC//IGNORE", "\x65\xcc\x81\xff", 4, "c99"},
  {"UTF-8-MAC", "UTF-8", "\x65\xcc\x81\xff", 4, "c99"},
  {"UTF-8", "UTF-8-MAC", "\x65\xcc\x81\x61\xff", 5, "c99"},
  {"UTF-8//IGNORE", "UTF-8-MAC", "\x65\xcc\x81\x61\xff", 5, "c99"},
  {"UTF-8", "UTF-8-MAC//IGNORE", "\x65\xcc\x81\x61\xff", 5, "c99"},
  {"UTF-8-MAC", "UTF-8", "\x65\xcc\x81\x61\xff", 5, "c99"},
  {"UTF-8", "UTF-8-MAC", "\x61\xc0\xaf\x62", 4, "c99"},
  {"UTF-8//IGNORE", "UTF-8-MAC", "\x61\xc0\xaf\x62", 4, "c99"},
  {"UTF-8", "UTF-8-MAC//IGNORE", "\x61\xc0\xaf\x62", 4, "c99"},
  {"UTF-8-MAC", "UTF-8", "\x61\xc0\xaf\x62", 4, "c99"},
  {"UTF-8", "UTF-8-MAC", "\x61\xc2\x41\x62", 4, "c99"},
  {"UTF-8//IGNORE", "UTF-8-MAC", "\x61\xc2\x41\x62", 4, "c99"},
  {"UTF-8", "UTF-8-MAC//IGNORE", "\x61\xc2\x41\x62", 4, "c99"},
  {"UTF-8-MAC", "UTF-8", "\x61\xc2\x41\x62", 4, "c99"},
  {"UTF-8", "UTF-8-MAC", "\x65", 1, "c99 +cc81 c99"},
  {"UTF-8", "UTF-8-MAC", "\x65", 1, "c99 r99 +cc81 c99"},
  {"UTF-8", "UTF-8-MAC", "\x65", 1, "c99 R +cc81 c99"},
  {"UTF-8-MAC", "UTF-8", "\x65", 1, "c99 +cc81 c99"},
  {"UTF-8-MAC", "UTF-8", "\x65", 1, "c99 r99 +cc81 c99"},
  {"UTF-8-MAC", "UTF-8", "\x65", 1, "c99 R +cc81 c99"},
  {"UTF-8", "UTF-8-MAC", "\x65\xcc", 2, "c99 +81 c99"},
  {"UTF-8", "UTF-8-MAC", "\x65\xcc", 2, "c99 r99 +81 c99"},
  {"UTF-8", "UTF-8-MAC", "\x65\xcc", 2, "c99 R +81 c99"},
  {"UTF-8-MAC", "UTF-8", "\x65\xcc", 2, "c99 +81 c99"},
  {"UTF-8-MAC", "UTF-8", "\x65\xcc", 2, "c99 r99 +81 c99"},
  {"UTF-8-MAC", "UTF-8", "\x65\xcc", 2, "c99 R +81 c99"},
  {"UTF-8", "UTF-8-MAC", "\xe1\x84\x80\xe1\x85\xa1", 6, "c99 +e186a8 c99"},
  {"UTF-8", "UTF-8-MAC", "\xe1\x84\x80\xe1\x85\xa1", 6, "c99 r99 +e186a8 c99"},
  {"UTF-8", "UTF-8-MAC", "\xe1\x84\x80\xe1\x85\xa1", 6, "c99 R +e186a8 c99"},
  {"UTF-8-MAC", "UTF-8", "\xe1\x84\x80\xe1\x85\xa1", 6, "c99 +e186a8 c99"},
  {"UTF-8-MAC", "UTF-8", "\xe1\x84\x80\xe1\x85\xa1", 6, "c99 r99 +e186a8 c99"},
  {"UTF-8-MAC", "UTF-8", "\xe1\x84\x80\xe1\x85\xa1", 6, "c99 R +e186a8 c99"},
  {"UTF-8", "UTF-8-MAC", "\xe1", 1, "c99 +8480 c99"},
  {"UTF-8", "UTF-8-MAC", "\xe1", 1, "c99 r99 +8480 c99"},
  {"UTF-8", "UTF-8-MAC", "\xe1", 1, "c99 R +8480 c99"},
  {"UTF-8-MAC", "UTF-8", "\xe1", 1, "c99 +8480 c99"},
  {"UTF-8-MAC", "UTF-8", "\xe1", 1, "c99 r99 +8480 c99"},
  {"UTF-8-MAC", "UTF-8", "\xe1", 1, "c99 R +8480 c99"},
  {"UTF-8", "UTF-8-MAC", "\x78\x65\xcc\x81\x79", 5, "c0 c99"},
  {"UTF-8-MAC", "UTF-8", "\x78\xe1\xba\xb1", 4, "c0 c99"},
  {"UTF-8-MAC", "UTF-8", "\x78\xea\xb0\x81", 4, "c0 c99"},
  {"UTF-8", "UTF-8-MAC", "\x78\xe1\x84\x80\xe1\x85\xa1\xe1\x86\xa8", 10, "c0 c99"},
  {"UTF-8", "UTF-8-MAC", "\x61\xcc\x9b\xcc\x9b\xcc\x81", 7, "c0 c99"},
  {"UTF-8", "UTF-8-MAC", "\x78\x65\xcc\x81\x79", 5, "c1 c99"},
  {"UTF-8-MAC", "UTF-8", "\x78\xe1\xba\xb1", 4, "c1 c99"},
  {"UTF-8-MAC", "UTF-8", "\x78\xea\xb0\x81", 4, "c1 c99"},
  {"UTF-8", "UTF-8-MAC", "\x78\xe1\x84\x80\xe1\x85\xa1\xe1\x86\xa8", 10, "c1 c99"},
  {"UTF-8", "UTF-8-MAC", "\x61\xcc\x9b\xcc\x9b\xcc\x81", 7, "c1 c99"},
  {"UTF-8", "UTF-8-MAC", "\x78\x65\xcc\x81\x79", 5, "c2 c99"},
  {"UTF-8-MAC", "UTF-8", "\x78\xe1\xba\xb1", 4, "c2 c99"},
  {"UTF-8-MAC", "UTF-8", "\x78\xea\xb0\x81", 4, "c2 c99"},
  {"UTF-8", "UTF-8-MAC", "\x78\xe1\x84\x80\xe1\x85\xa1\xe1\x86\xa8", 10, "c2 c99"},
  {"UTF-8", "UTF-8-MAC", "\x61\xcc\x9b\xcc\x9b\xcc\x81", 7, "c2 c99"},
  {"UTF-8", "UTF-8-MAC", "\x78\x65\xcc\x81\x79", 5, "c3 c99"},
  {"UTF-8-MAC", "UTF-8", "\x78\xe1\xba\xb1", 4, "c3 c99"},
  {"UTF-8-MAC", "UTF-8", "\x78\xea\xb0\x81", 4, "c3 c99"},
  {"UTF-8", "UTF-8-MAC", "\x78\xe1\x84\x80\xe1\x85\xa1\xe1\x86\xa8", 10, "c3 c99"},
  {"UTF-8", "UTF-8-MAC", "\x61\xcc\x9b\xcc\x9b\xcc\x81", 7, "c3 c99"},
  {"UTF-8", "UTF-8-MAC", "\x78\x65\xcc\x81\x79", 5, "c4 c99"},
  {"UTF-8-MAC", "UTF-8", "\x78\xe1\xba\xb1", 4, "c4 c99"},
  {"UTF-8-MAC", "UTF-8", "\x78\xea\xb0\x81", 4, "c4 c99"},
  {"UTF-8", "UTF-8-MAC", "\x78\xe1\x84\x80\xe1\x85\xa1\xe1\x86\xa8", 10, "c4 c99"},
  {"UTF-8", "UTF-8-MAC", "\x61\xcc\x9b\xcc\x9b\xcc\x81", 7, "c4 c99"},
  {"UTF-8", "UTF-8-MAC", "\x78\x65\xcc\x81\x79", 5, "c5 c99"},
  {"UTF-8-MAC", "UTF-8", "\x78\xe1\xba\xb1", 4, "c5 c99"},
  {"UTF-8-MAC", "UTF-8", "\x78\xea\xb0\x81", 4, "c5 c99"},
  {"UTF-8", "UTF-8-MAC", "\x78\xe1\x84\x80\xe1\x85\xa1\xe1\x86\xa8", 10, "c5 c99"},
  {"UTF-8", "UTF-8-MAC", "\x61\xcc\x9b\xcc\x9b\xcc\x81", 7, "c5 c99"},
  {"UTF-8", "UTF-8-MAC", "\x78\x65\xcc\x81\x79", 5, "c6 c99"},
  {"UTF-8-MAC", "UTF-8", "\x78\xe1\xba\xb1", 4, "c6 c99"},
  {"UTF-8-MAC", "UTF-8", "\x78\xea\xb0\x81", 4, "c6 c99"},
  {"UTF-8", "UTF-8-MAC", "\x78\xe1\x84\x80\xe1\x85\xa1\xe1\x86\xa8", 10, "c6 c99"},
  {"UTF-8", "UTF-8-MAC", "\x61\xcc\x9b\xcc\x9b\xcc\x81", 7, "c6 c99"},
  {"UTF-8", "UTF-8-MAC", "\x78\x65\xcc\x81\x79", 5, "c7 c99"},
  {"UTF-8-MAC", "UTF-8", "\x78\xe1\xba\xb1", 4, "c7 c99"},
  {"UTF-8-MAC", "UTF-8", "\x78\xea\xb0\x81", 4, "c7 c99"},
  {"UTF-8", "UTF-8-MAC", "\x78\xe1\x84\x80\xe1\x85\xa1\xe1\x86\xa8", 10, "c7 c99"},
  {"UTF-8", "UTF-8-MAC", "\x61\xcc\x9b\xcc\x9b\xcc\x81", 7, "c7 c99"},
};

static const char* error(size_t r) {
  return r != (size_t)-1 ? "-" : errno == E2BIG ? "E2BIG" : errno == EINVAL ? "EINVAL" : errno == EILSEQ ? "EILSEQ" : "?";
}

static void run(size_t i) {
  char in[64], out[128], ops[64], *ip = in;
  size_t have = cases[i].len;
  iconv_t cd = iconv_open(cases[i].to, cases[i].from);

  if (cd == (iconv_t)-1) {
    printf("%zu: not opened\n", i);
    return;
  }
  memcpy(in, cases[i].in, have);
  strcpy(ops, cases[i].ops);
  printf("%zu:", i);
  for (char* op = strtok(ops, " "); op; op = strtok(NULL, " ")) {
    if (*op == '+') {
      memmove(in, ip, have);
      ip = in;
      for (char* h = op + 1; h[0] && h[1]; h += 2) {
        char hex[3] = {h[0], h[1], 0};
        in[have++] = (char)strtoul(hex, NULL, 16);
      }
      continue;
    }
    size_t left = *op == 'R' ? 0 : (size_t)atoi(op + 1), before = have, r;
    char* o = out;

    if (*op == 'c')
      r = iconv(cd, &ip, &have, &o, &left);
    else
      r = iconv(cd, NULL, NULL, *op == 'r' ? &o : NULL, *op == 'r' ? &left : NULL);
    printf(" [%s %zd %s %zu ", op, (ssize_t)r, error(r), before - have);
    for (char* p = out; p < o; p++)
      printf("%02x", (unsigned char)*p);
    printf("]");
  }
  printf("\n");
  iconv_close(cd);
}

// One conversion of n bytes. Returns the number of output bytes, or -1.
static int convert(iconv_t cd, const char* in, size_t n, char* out, size_t size) {
  char *ip = (char*)in, *op = out;
  size_t left = size;

  return iconv(cd, &ip, &n, &op, &left) == (size_t)-1 || n ? -1 : (int)(size - left);
}

static int utf8(unsigned c, char* o) {
  if (c < 0x80) {
    o[0] = (char)c;
    return 1;
  }
  int n = c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
  for (int i = n - 1; i > 0; i--, c >>= 6)
    o[i] = (char)(0x80 | (c & 0x3f));
  o[0] = (char)((0xf00 >> n) | c);
  return n;
}

static unsigned long long hash(unsigned long long h, const char* p, int n) {
  h = (h ^ (unsigned)(n + 1)) * 0x100000001b3ULL;
  for (int i = 0; i < n; i++)
    h = (h ^ (unsigned char)p[i]) * 0x100000001b3ULL;
  return h;
}

int main(void) {
  iconv_t dec = iconv_open("UTF-8-MAC", "UTF-8"), comp = iconv_open("UTF-8", "UTF-8-MAC");
  unsigned long long hd = 0, hc = 0;
  unsigned changed = 0, kept = 0;

  if (dec == (iconv_t)-1 || comp == (iconv_t)-1) {
    printf("UTF-8-MAC: not opened\n");
    return 1;
  }
  for (unsigned c = 0; c < 0x10000; c++) {
    char in[4], mac[32], back[32];
    if (c >= 0xd800 && c < 0xe000)
      continue;
    int n = utf8(c, in), m = convert(dec, in, n, mac, sizeof mac);
    hd = hash(hd, mac, m);
    if (m < 0)
      continue;
    int b = convert(comp, mac, m, back, sizeof back);
    hc = hash(hc, back, b);
    changed += m != n || memcmp(in, mac, n);
    kept += b == n && !memcmp(in, back, n);
  }
  printf("decomposed %016llx, %u changed\n", hd, changed);
  printf("composed %016llx, %u as before\n", hc, kept);
  for (size_t i = 0; i < sizeof cases / sizeof *cases; i++)
    run(i);

  // Above U+FFFF: a character without a decomposition, a musical symbol with one, and the excluded range.
  static const struct {
    unsigned cp, mac[3];
    int n;
  } above[] = {{0x10000, {0x10000}, 1}, {0x1f600, {0x1f600}, 1}, {0x1d160, {0x1d158, 0x1d165, 0x1d16e}, 3},
               {0x2f800, {0x2f800}, 1}, {0x10ffff, {0x10ffff}, 1}};
  for (size_t i = 0; i < sizeof above / sizeof *above; i++) {
    char in[4], want[16], mac[16], back[16];
    int n = utf8(above[i].cp, in), w = 0;

    for (int k = 0; k < above[i].n; k++)
      w += utf8(above[i].mac[k], want + w);
    int m = convert(dec, in, n, mac, sizeof mac);
    int b = convert(comp, want, w, back, sizeof back);
    // The musical symbol stays decomposed: it is a composition exclusion.
    if (m != w || memcmp(mac, want, w) || b != w || memcmp(back, want, w)) {
      fprintf(stderr, "iconv-utf8mac: U+%04X\n", above[i].cp);
      return 1;
    }
  }
  return 0;
}
