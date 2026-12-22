/* strlen, in a file of its own: a program that defines its own must not get a second one from libc.a. build.sh compiles
   it directly, without tools/split-libc.py. */
#include "../libc-shared.h"

size_t strlen(const char* s) {
  const char* p = s;
  word z;

  for (; !WORD_ALIGNED(p); p++)
    if (!*p)
      return p - s;
  while (!(z = WORD_ZERO(*(const word*)p)))
    p += sizeof(word);
  return p - s + WORD_FIRST(z);
}
