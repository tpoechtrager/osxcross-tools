/* memmove, in a file of its own: a program that defines its own must not get a second one from libc.a. build.sh compiles
   it directly, without tools/split-libc.py. */
#include "../libc-shared.h"

void* memmove(void* d, const void* s, size_t n) {
  unsigned char* a = d;
  const unsigned char* b = s;

  if (a < b)
    while (n--)
      *a++ = *b++;
  else
    while (n--)
      a[n] = b[n];

  return d;
}
