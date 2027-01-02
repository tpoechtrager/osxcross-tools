/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* strrchr. */
#include "../libc-shared.h"
#include "find-char.h"

char* strrchr(const char* s, int c) {
  return (char*)find_last_char((const byte*)s, (byte)c);
}
