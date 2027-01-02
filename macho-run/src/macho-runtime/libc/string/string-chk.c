/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The checked variants that the SDK headers turn memcpy and friends into when optimizing. The object size is not
   checked. They are a unit of their own: the functions they call are interposable (dyld/interposable.c), and a call
   inside the unit of their definition would not reach a replacement. On macOS the checked variants of libsystem_c
   call the functions of libsystem_platform through binds, so that an AddressSanitizer runtime sees the access. */
#include <stddef.h>

void* memcpy(void*, const void*, size_t);
void* memmove(void*, const void*, size_t);
void* memset(void*, int, size_t);
char* strcpy(char*, const char*);
char* strncpy(char*, const char*, size_t);
char* strcat(char*, const char*);
char* strncat(char*, const char*, size_t);
size_t strlen(const char*);

void* __memcpy_chk(void* d, const void* s, size_t n, size_t os) {
  (void)os;
  return memcpy(d, s, n);
}

void* __memmove_chk(void* d, const void* s, size_t n, size_t os) {
  (void)os;
  return memmove(d, s, n);
}

void* __memset_chk(void* d, int c, size_t n, size_t os) {
  (void)os;
  return memset(d, c, n);
}

char* __strcpy_chk(char* d, const char* s, size_t os) {
  (void)os;
  memmove(d, s, strlen(s) + 1); /* as libsystem_c: stpcpy calls memmove */
  return d;
}

char* __strncpy_chk(char* d, const char* s, size_t n, size_t os) {
  (void)os;
  return strncpy(d, s, n);
}

char* __strcat_chk(char* d, const char* s, size_t os) {
  (void)os;
  memmove(d + strlen(d), s, strlen(s) + 1);
  return d;
}

char* __strncat_chk(char* d, const char* s, size_t n, size_t os) {
  (void)os;
  return strncat(d, s, n);
}
