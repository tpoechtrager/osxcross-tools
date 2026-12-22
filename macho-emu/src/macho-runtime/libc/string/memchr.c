/* memchr, in a file of its own: a program that defines its own must not get a second one from libc.a. build.sh compiles
   it directly, without tools/split-libc.py. */
#include "../libc-shared.h"

void* memchr(const void* s, int c, size_t n) {
  const unsigned char* p = s;
  const word k = WORD_ONES * (unsigned char)c;

  for (; n && !WORD_ALIGNED(p); n--, p++)
    if (*p == (unsigned char)c)
      return (void*)p;
  for (; n >= sizeof(word); n -= sizeof(word), p += sizeof(word)) {
    word w = *(const word*)p ^ k, z = WORD_ZERO(w);

    if (z)
      return (void*)(p + WORD_FIRST(z));
  }
  for (; n; n--, p++)
    if (*p == (unsigned char)c)
      return (void*)p;

  return 0;
}
