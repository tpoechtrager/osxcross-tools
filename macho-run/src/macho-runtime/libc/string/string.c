/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The string functions without a file of their own.
   tools/split-libc.py cuts one unit per global function out of this file. */
#include "../libc-shared.h"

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
