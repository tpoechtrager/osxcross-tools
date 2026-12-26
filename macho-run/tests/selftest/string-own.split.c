/* A program with its own memcpy or memmove. */
//--- string-own-memcpy.c
/* A static program with a memcpy of its own that copies with memmove, and the other way round: the memmove of libc.a
   must not call the program's memcpy. */
#include <stddef.h>
#include <stdio.h>

void* memcpy(void*, const void*, size_t);
void* memmove(void*, const void*, size_t);

static int calls;

void* memcpy(void* d, const void* s, size_t n) {
  calls++;
  return memmove(d, s, n);
}

static void* (*volatile copy)(void*, const void*, size_t) = memcpy;
static void* (*volatile move)(void*, const void*, size_t) = memmove;

int main(void) {
  static char src[300], dst[300];

  for (int i = 0; i < 300; i++)
    src[i] = (char)(i * 7 + 1);
  if (copy(dst, src, sizeof src) != dst || calls != 1)
    return 1;
  for (int i = 0; i < 300; i++)
    if (dst[i] != src[i])
      return 2;
  if (move(dst, src + 1, sizeof src - 1) != dst || calls != 1 || dst[0] != src[1] || dst[298] != src[299])
    return 3;
  puts("ok");
  return 0;
}
//--- string-own-memmove.c
/* A static program with a memmove of its own that copies with memcpy: the memcpy of libc.a must not come back to it. */
#include <stddef.h>
#include <stdio.h>

void* memcpy(void*, const void*, size_t);
void* memmove(void*, const void*, size_t);

static int calls;

void* memmove(void* d, const void* s, size_t n) {
  char* a = d;
  const char* b = s;

  calls++;
  if (a + n <= b || b + n <= a)
    return memcpy(d, s, n);
  if (a < b)
    while (n--)
      *a++ = *b++;
  else
    while (n--)
      a[n] = b[n];
  return d;
}

static void* (*volatile move)(void*, const void*, size_t) = memmove;

int main(void) {
  static char src[300], dst[300];

  for (int i = 0; i < 300; i++)
    src[i] = (char)(i * 7 + 1);
  if (move(dst, src, sizeof src) != dst || calls != 1)
    return 1;
  for (int i = 0; i < 300; i++)
    if (dst[i] != src[i])
      return 2;
  puts("ok");
  return 0;
}
