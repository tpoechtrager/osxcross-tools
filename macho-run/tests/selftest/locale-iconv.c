// iconv (libc/locale/iconv.c): suffixes, byte order marks, a call that is cut short, and the names of GNU libiconv.
// Exit code 0 when all checks pass, else 1 (the line is on stderr).
#include <errno.h>
#include <iconv.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define CHECK(c)                                                  \
  do {                                                            \
    if (!(c)) {                                                   \
      fprintf(stderr, "locale-iconv: line %d: %s\n", __LINE__, #c); \
      exit(1);                                                    \
    }                                                             \
  } while (0)

extern iconv_t libiconv_open(const char*, const char*);
extern size_t libiconv(iconv_t, char**, size_t*, char**, size_t*);
extern int libiconv_close(iconv_t);

// Converts in[0..n) and returns the result of iconv; out receives the bytes.
static size_t run(const char* to, const char* from, const char* in, size_t n, char* out, size_t* outlen, size_t* left) {
  iconv_t cd = iconv_open(to, from);
  char* ip = (char*)in;
  char* op = out;
  size_t il = n, ol = *outlen, r;

  CHECK(cd != (iconv_t)-1);
  r = iconv(cd, &ip, &il, &op, &ol);
  *outlen = op - out;
  *left = il;
  iconv_close(cd);
  return r;
}

int main(void) {
  char out[64];
  size_t len, left, r;

  // //TRANSLIT replaces what the target cannot hold, and counts it.
  len = sizeof out;
  r = run("ASCII//TRANSLIT", "UTF-8", "a\xc3\xa9z\xe2\x82\xac", 7, out, &len, &left);
  CHECK(r == 2 && left == 0 && len == 7 && !memcmp(out, "a'ezEUR", 7));
  // //IGNORE drops it, and counts it too.
  len = sizeof out;
  r = run("ASCII//IGNORE", "UTF-8", "a\xc3\xa9z", 4, out, &len, &left);
  CHECK(r == 1 && left == 0 && len == 2 && !memcmp(out, "az", 2));
  // Invalid input is skipped with //IGNORE on the source side too.
  len = sizeof out;
  r = run("UTF-8//IGNORE", "UTF-8", "a\xff" "b", 3, out, &len, &left);
  CHECK(r == 0 && left == 0 && len == 2 && !memcmp(out, "ab", 2));
  len = sizeof out;
  r = run("ASCII//TRANSLIT//IGNORE", "ISO-8859-1", "a\xe9", 2, out, &len, &left);
  CHECK(r == 1 && len == 3 && !memcmp(out, "a'e", 3));
  // Without a suffix: EILSEQ at the character, and what came before is converted.
  len = sizeof out;
  errno = 0;
  r = run("ASCII", "UTF-8", "ab\xc3\xa9z", 5, out, &len, &left);
  CHECK(r == (size_t)-1 && errno == EILSEQ && len == 2 && left == 3);
  // Incomplete input is EINVAL.
  len = sizeof out;
  errno = 0;
  r = run("UTF-16LE", "UTF-8", "a\xe2\x82", 3, out, &len, &left);
  CHECK(r == (size_t)-1 && errno == EINVAL && len == 2 && left == 2);
  // A full output buffer is E2BIG, and the character that did not fit stays in the input.
  len = 3;
  errno = 0;
  r = run("UTF-16LE", "UTF-8", "abc", 3, out, &len, &left);
  CHECK(r == (size_t)-1 && errno == E2BIG && len == 2 && left == 2);

  // Names: any case, and the GNU names.
  CHECK(iconv_open("utf-8", "Latin1") != (iconv_t)-1);
  CHECK(iconv_open("WCHAR_T", "UTF-8") != (iconv_t)-1);
  errno = 0;
  CHECK(iconv_open("EBCDIC-NOT-HERE", "UTF-8") == (iconv_t)-1 && errno == EINVAL);
  errno = 0;
  CHECK(iconv_open("UTF-8//NOSUCH", "UTF-8") != (iconv_t)-1);
  {
    iconv_t cd = libiconv_open("UTF-16BE", "UTF-8");
    char* ip = "A";
    char* op = out;
    size_t il = 1, ol = 8;

    CHECK(cd != (iconv_t)-1);
    CHECK(libiconv(cd, &ip, &il, &op, &ol) == 0 && op == out + 2 && !memcmp(out, "\0A", 2));
    CHECK(libiconv_close(cd) == 0);
  }

  // The byte order mark of UTF-16 and UTF-32 comes once, at the first character, and a reset starts over.
  {
    iconv_t cd = iconv_open("UTF-16", "UTF-8");
    char* ip = "ab";
    char* op = out;
    size_t il = 1, ol = sizeof out;

    CHECK(iconv(cd, &ip, &il, &op, &ol) == 0 && op == out + 4 && !memcmp(out, "\xfe\xff" "\0a", 4));
    il = 1;
    CHECK(iconv(cd, &ip, &il, &op, &ol) == 0 && op == out + 6 && !memcmp(out + 4, "\0b", 2));
    CHECK(iconv(cd, NULL, NULL, NULL, NULL) == 0); // reset
    ip = "c";
    il = 1;
    CHECK(iconv(cd, &ip, &il, &op, &ol) == 0 && op == out + 10 && !memcmp(out + 6, "\xfe\xff" "\0c", 4));
    iconv_close(cd);
  }
  // The byte order of input with a mark, then the next call keeps it.
  {
    iconv_t cd = iconv_open("UTF-8", "UTF-16");
    char* ip = "\xfe\xff\0a";
    char* op = out;
    size_t il = 4, ol = sizeof out;

    CHECK(iconv(cd, &ip, &il, &op, &ol) == 0 && op == out + 1 && out[0] == 'a');
    ip = "\0b";
    il = 2;
    CHECK(iconv(cd, &ip, &il, &op, &ol) == 0 && op == out + 2 && out[1] == 'b');
    iconv_close(cd);
  }
  // Without a mark: big endian (macOS 26). UTF-16LE keeps U+FEFF as a character.
  len = sizeof out;
  r = run("UTF-8", "UTF-16", "\0a", 2, out, &len, &left);
  CHECK(r == 0 && len == 1 && out[0] == 'a');
  len = sizeof out;
  r = run("UTF-8", "UTF-16", "A\0", 2, out, &len, &left);
  CHECK(r == 0 && len == 3 && !memcmp(out, "\xe4\x84\x80", 3));
  // The output of "UTF-16" and "UTF-32": a mark, then big endian. UCS-2 and UCS-4: big endian, no mark.
  len = sizeof out;
  r = run("UTF-16", "UTF-8", "A", 1, out, &len, &left);
  CHECK(r == 0 && len == 4 && !memcmp(out, "\xfe\xff\0A", 4));
  len = sizeof out;
  r = run("UTF-32", "UTF-8", "A", 1, out, &len, &left);
  CHECK(r == 0 && len == 8 && !memcmp(out, "\0\0\xfe\xff\0\0\0A", 8));
  len = sizeof out;
  r = run("UCS-2", "UTF-8", "A", 1, out, &len, &left);
  CHECK(r == 0 && len == 2 && !memcmp(out, "\0A", 2));
  len = sizeof out;
  r = run("UCS-4", "UTF-8", "A", 1, out, &len, &left);
  CHECK(r == 0 && len == 4 && !memcmp(out, "\0\0\0A", 4));
  len = sizeof out;
  r = run("WCHAR_T", "UTF-8", "A", 1, out, &len, &left);
  CHECK(r == 0 && len == 4 && !memcmp(out, "A\0\0\0", 4));
  // //TRANSLIT of an umlaut: macOS 26 writes a quotation mark and the letter.
  len = sizeof out;
  r = run("ASCII//TRANSLIT", "UTF-8", "\xc3\xa4", 2, out, &len, &left);
  CHECK(len == 2 && !memcmp(out, "\"a", 2));
  // A character that the target lacks, without a suffix: error and no output.
  len = sizeof out;
  errno = 0;
  r = run("ISO-8859-1", "UTF-8", "\xe2\x82\xac", 3, out, &len, &left);
  CHECK(r == (size_t)-1 && errno == EILSEQ && len == 0);
  len = sizeof out;
  r = run("UTF-8", "UTF-16LE", "\xff\xfe", 2, out, &len, &left);
  CHECK(r == 0 && len == 3 && !memcmp(out, "\xef\xbb\xbf", 3));
  // Surrogate pairs.
  len = sizeof out;
  r = run("UTF-8", "UTF-16BE", "\xd8\x3d\xde\x00", 4, out, &len, &left);
  CHECK(r == 0 && len == 4 && !memcmp(out, "\xf0\x9f\x98\x80", 4));
  len = sizeof out;
  r = run("UTF-16BE", "UTF-8", "\xf0\x9f\x98\x80", 4, out, &len, &left);
  CHECK(r == 0 && len == 4 && !memcmp(out, "\xd8\x3d\xde\x00", 4));
  // wchar_t of the program.
  {
    wchar_t w[4] = {0x41, 0xe9, 0x1f600, 0};
    len = sizeof out;
    r = run("UTF-8", "WCHAR_T", (const char*)w, 12, out, &len, &left);
    CHECK(r == 0 && len == 7 && !memcmp(out, "A\xc3\xa9\xf0\x9f\x98\x80", 7));
  }
  // iconv_close of an invalid handle.
  errno = 0;
  CHECK(iconv_close((iconv_t)-1) == -1 && errno == EBADF);
  puts("locale-iconv ok");
  return 0;
}
