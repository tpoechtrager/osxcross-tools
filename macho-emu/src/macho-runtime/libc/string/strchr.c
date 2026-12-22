/* strchr, in a file of its own: a program that defines its own must not get a second one from libc.a. build.sh compiles
   it directly, without tools/split-libc.py. */
#include "../libc-shared.h"

char* strchr(const char* s, int c) {
  const word k = WORD_ONES * (unsigned char)c;

  for (; !WORD_ALIGNED(s); s++) {
    if (*s == (char)c)
      return (char*)s;
    if (!*s)
      return 0;
  }
  for (;; s += sizeof(word)) {
    word w = *(const word*)s, x = w ^ k;

    if (WORD_ZERO(w) | WORD_ZERO(x))
      break;
  }
  for (;; s++) {
    if (*s == (char)c)
      return (char*)s;
    if (!*s)
      return 0;
  }
}
