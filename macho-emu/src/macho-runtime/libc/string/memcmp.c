/* memcmp, in a file of its own: a program that defines its own must not get a second one from libc.a. build.sh compiles
   it directly, without tools/split-libc.py. */
#include "../libc-shared.h"

int memcmp(const void* x, const void* y, size_t n) {
  const unsigned char *a = x, *b = y;

  for (; n >= sizeof(word); n -= sizeof(word), a += sizeof(word), b += sizeof(word)) {
    word d = word_at(a) ^ word_at(b);

    if (d) {
      size_t i = WORD_FIRST(d);
      return a[i] - b[i];
    }
  }

  for (; n; n--, a++, b++)
    if (*a != *b)
      return *a - *b;

  return 0;
}
