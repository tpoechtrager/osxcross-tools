/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* digittoint, isascii and toascii as functions; <ctype.h> usually inlines them. */

int digittoint(int c) {
  if (c >= '0' && c <= '9')
    return c - '0';

  if (c >= 'a' && c <= 'f')
    return c - 'a' + 10;

  if (c >= 'A' && c <= 'F')
    return c - 'A' + 10;

  return 0;
}

int isascii(int c) {
  return (c & ~0x7f) == 0;
}

int toascii(int c) {
  return c & 0x7f;
}
