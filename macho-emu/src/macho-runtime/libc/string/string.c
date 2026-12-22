/* The string functions without a file of their own.
   tools/split-libc.py cuts one unit per global function out of this file. */
#include "../libc-shared.h"

size_t strnlen(const char* s, size_t m) {
  const char* e = memchr(s, 0, m);

  return e ? (size_t)(e - s) : m;
}

char* strcpy(char* d, const char* s) {
  char* r = d;

  while ((*d++ = *s++))
    ;
  return r;
}

char* strncpy(char* d, const char* s, size_t n) {
  size_t i = 0;

  for (; i < n && s[i]; i++)
    d[i] = s[i];
  for (; i < n; i++)
    d[i] = 0;

  return d;
}

char* strcat(char* d, const char* s) {
  strcpy(d + strlen(d), s);
  return d;
}

char* strncat(char* d, const char* s, size_t n) {
  char* e = d + strlen(d);

  while (n-- && *s)
    *e++ = *s++;
  *e = 0;
  return d;
}

int strncmp(const char* a, const char* b, size_t n) {
  for (; n >= sizeof(word) && WORD_IN_PAGE(a) && WORD_IN_PAGE(b); n -= sizeof(word)) {
    word w = word_at(a);

    if (w != word_at(b) || WORD_ZERO(w))
      break;
    a += sizeof(word), b += sizeof(word);
  }
  for (; n; n--, a++, b++) {
    if (*a != *b)
      return *(const unsigned char*)a - *(const unsigned char*)b;
    if (!*a)
      break;
  }

  return 0;
}

char* strrchr(const char* s, int c) {
  const char* r = 0;

  for (;; s++) {
    if (*s == (char)c)
      r = s;
    if (!*s)
      return (char*)r;
  }
}

char* strstr(const char* h, const char* n) {
  size_t l = strlen(n);

  if (!l)
    return (char*)h;
  for (; *h; h++)
    if (*h == *n && !strncmp(h, n, l))
      return (char*)h;

  return 0;
}

size_t strspn(const char* s, const char* a) {
  size_t n = 0;

  while (s[n] && strchr(a, s[n]))
    n++;
  return n;
}

size_t strcspn(const char* s, const char* r) {
  size_t n = 0;

  while (s[n] && !strchr(r, s[n]))
    n++;
  return n;
}

char* strpbrk(const char* s, const char* a) {
  s += strcspn(s, a);
  return *s ? (char*)s : 0;
}

int strcasecmp(const char* a, const char* b) {
  while (*a && tolower((unsigned char)*a) == tolower((unsigned char)*b))
    a++, b++;

  return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

void bzero(void* p, size_t n) {
  memset(p, 0, n);
}

/* Clang for macOS calls __bzero for memset (p, 0, n). */
void __bzero(void* p, size_t n) {
  memset(p, 0, n);
}

void bcopy(const void* s, void* d, size_t n) {
  memmove(d, s, n);
}

void memset_pattern4(void* d, const void* p, size_t n) {
  size_t i;

  for (i = 0; i < n; i++)
    ((char*)d)[i] = ((const char*)p)[i & 3];
}

void memset_pattern8(void* d, const void* p, size_t n) {
  size_t i;

  for (i = 0; i < n; i++)
    ((char*)d)[i] = ((const char*)p)[i & 7];
}

void memset_pattern16(void* d, const void* p, size_t n) {
  size_t i;

  for (i = 0; i < n; i++)
    ((char*)d)[i] = ((const char*)p)[i & 15];
}
