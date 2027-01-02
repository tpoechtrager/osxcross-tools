/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* strchr. */
#include "../libc-shared.h"
#include "find-char.h"

char* strchr(const char* s, int c) {
  return (char*)find_char((const byte*)s, (byte)c);
}
