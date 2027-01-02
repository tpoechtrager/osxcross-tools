/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* memchr. */
#include "../libc-shared.h"
#include "find.h"

void* memchr(const void* s, int c, size_t n) {
  return (void*)find_byte(s, (byte)c, n);
}
