/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The character classes and case mapping of <ctype.h>.
   tools/split-libc.py cuts one unit per global function out of this file. */
#include "../libc-shared.h"

static void init_ctype(void) {
  int c;

  for (c = 0; c < 256; c++) {
    unsigned t = 0;
    int lower = c >= 'a' && c <= 'z', upper = c >= 'A' && c <= 'Z';
    int digit = c >= '0' && c <= '9';
    int xd = digit || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');

    if (c >= 128)
      continue;
    if (lower || upper)
      t |= _CTYPE_A;
    if (lower)
      t |= _CTYPE_L;
    if (upper)
      t |= _CTYPE_U;
    if (digit)
      t |= _CTYPE_D;
    if (xd)
      t |= _CTYPE_X | (digit ? c - '0' : (c | 32) - 'a' + 10);
    if (c < 32 || c == 127)
      t |= _CTYPE_C;
    if (c == ' ' || (c >= 9 && c <= 13))
      t |= _CTYPE_S;
    if (c == ' ' || c == 9)
      t |= _CTYPE_B;
    if (c >= 32 && c < 127)
      t |= _CTYPE_R;
    if (c > 32 && c < 127)
      t |= _CTYPE_G;
    if (c > 32 && c < 127 && !lower && !upper && !digit)
      t |= _CTYPE_P;
    _DefaultRuneLocale.__runetype[c] = t;
    _DefaultRuneLocale.__maplower[c] = upper ? c + 32 : c;
    _DefaultRuneLocale.__mapupper[c] = lower ? c - 32 : c;
  }
}

/* The SDK declares these as inline functions that are also needed out of line. */
int isalnum(int c) {
  return __istype(c, _CTYPE_A | _CTYPE_D);
}

int isalpha(int c) {
  return __istype(c, _CTYPE_A);
}

int isblank(int c) {
  return __istype(c, _CTYPE_B);
}

int iscntrl(int c) {
  return __istype(c, _CTYPE_C);
}

int isdigit(int c) {
  return __isctype(c, _CTYPE_D);
}

int isgraph(int c) {
  return __istype(c, _CTYPE_G);
}

int islower(int c) {
  return __istype(c, _CTYPE_L);
}

int isprint(int c) {
  return __istype(c, _CTYPE_R);
}

int ispunct(int c) {
  return __istype(c, _CTYPE_P);
}

int isspace(int c) {
  return __istype(c, _CTYPE_S);
}

int isupper(int c) {
  return __istype(c, _CTYPE_U);
}

int isxdigit(int c) {
  return __isctype(c, _CTYPE_X);
}

int toupper(int c) {
  return __toupper(c);
}

int tolower(int c) {
  return __tolower(c);
}
