/* strcmp, in a file of its own: a program that defines its own must not get a second one from libc.a. build.sh compiles
   it directly, without tools/split-libc.py. */
#include "../libc-shared.h"

int strcmp(const char* a, const char* b) {
  while (WORD_IN_PAGE(a) && WORD_IN_PAGE(b)) {
    word w = word_at(a);

    if (w != word_at(b) || WORD_ZERO(w))
      break;
    a += sizeof(word), b += sizeof(word);
  }
  while (*a && *a == *b)
    a++, b++;

  /* The difference of the bytes, as on macOS 26 (Clang folds calls with constant arguments to -1, 0 or 1). */
  return *(const unsigned char*)a - *(const unsigned char*)b;
}
