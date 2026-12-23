/* memcmp, memchr, strlen, strnlen, strcmp, strncmp and strchr against a loop over the bytes, at every alignment and with
   the end of the data at the end of a page that no mapping follows. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

extern size_t strnlen(const char*, size_t); /* the iPhoneOS 4.2 SDK does not declare it */

/* No calls that the compiler knows. */
static int (*volatile cmp)(const void*, const void*, size_t) = memcmp;
static void* (*volatile chr)(const void*, int, size_t) = memchr;
static size_t (*volatile len)(const char*) = strlen;
static size_t (*volatile nlen)(const char*, size_t) = strnlen;
static int (*volatile scmp)(const char*, const char*) = strcmp;
static int (*volatile sncmp)(const char*, const char*, size_t) = strncmp;
static char* (*volatile schr)(const char*, int) = strchr;

static int sign(int x) {
  return (x > 0) - (x < 0);
}

static void check(int ok, const char* what, size_t n, size_t off, size_t at) {
  if (!ok) {
    printf("%s: length %lu, offset %lu, position %lu\n", what, (unsigned long)n, (unsigned long)off, (unsigned long)at);
    exit(1);
  }
}

/* The last bytes of a page whose neighbour is not mapped. */
static unsigned char* page_end(void) {
  size_t page = (size_t)getpagesize();
  unsigned char* p = mmap(0, 2 * page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);

  if (p == MAP_FAILED || munmap(p + page, page))
    exit(2);
  return p + page;
}

int main(void) {
  static const unsigned char other[] = {0x01, 0x7f, 0x80, 0x81, 0xfe, 0xff};
  unsigned char *a = page_end(), *b = page_end();

  for (size_t n = 0; n <= 35; n++) {
    /* Data of N bytes that ends at the end of the page (OFF 0) or before it. */
    for (size_t off = 0; off < 9; off++) {
      unsigned char *x = a - n - off, *y = b - n;

      memset(a - 64, 0x55, 64);
      memset(b - 64, 0x55, 64);
      check(cmp(x, y, n) == 0, "memcmp equal", n, off, 0);
      check(!chr(x, 0x54, n), "memchr none", n, off, 0);
      check(nlen((char*)x, n) == n, "strnlen none", n, off, 0);
      check(sncmp((char*)x, (char*)y, n) == 0, "strncmp equal", n, off, 0);

      for (size_t at = 0; at < n; at++) {
        for (size_t k = 0; k < sizeof other; k++) {
          int d = 0x55 - other[k];

          y[at] = other[k];
          if (at + 1 < n)
            y[n - 1] = 0xaa; /* a later difference does not count */
          check(sign(cmp(x, y, n)) == sign(d), "memcmp", n, off, at);
          check(sign(cmp(y, x, n)) == -sign(d), "memcmp reversed", n, off, at);
          check(sign(sncmp((char*)x, (char*)y, n)) == sign(d), "strncmp", n, off, at);
          check(sncmp((char*)x, (char*)y, at) == 0, "strncmp short", n, off, at);
          check(chr(y, other[k], n) == y + at, "memchr", n, off, at);
          check(chr(y, other[k] | 0x100, n) == y + at, "memchr int", n, off, at);
          check(!chr(y, other[k], at), "memchr short", n, off, at);
          y[n - 1] = 0x55;
          y[at] = 0x55;
        }

        /* A string of AT bytes; what follows the NUL does not count. */
        x[at] = y[at] = 0;
        if (at + 1 < n)
          x[at + 1] = 0x33;
        check(len((char*)x) == at && len((char*)y) == at, "strlen", n, off, at);
        check(nlen((char*)y, n) == at && nlen((char*)y, (size_t)-1) == at, "strnlen", n, off, at);
        check(scmp((char*)x, (char*)y) == 0, "strcmp equal", n, off, at);
        check(sncmp((char*)x, (char*)y, (size_t)-1) == 0, "strncmp string", n, off, at);
        check(schr((char*)y, 0) == (char*)y + at, "strchr end", n, off, at);
        check(!schr((char*)y, 0x33), "strchr none", n, off, at);

        for (size_t k = 0; k < at; k++) {
          y[k] = 0xd5; /* only the high bit differs */
          check(schr((char*)y, 0xd5) == (char*)y + k, "strchr", n, off, k);
          check(scmp((char*)x, (char*)y) < 0 && scmp((char*)y, (char*)x) > 0, "strcmp", n, off, k);
          y[k] = 0;
          check(scmp((char*)x, (char*)y) > 0 && scmp((char*)y, (char*)x) < 0, "strcmp shorter", n, off, k);
          y[k] = 0x55;
        }

        if (at + 1 < n)
          x[at + 1] = 0x55;
        x[at] = y[at] = 0x55;
      }
    }
  }

  printf("ok\n");
  return 0;
}
