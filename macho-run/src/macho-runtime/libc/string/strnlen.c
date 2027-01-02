/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* strnlen. */
#include "../libc-shared.h"
#include "find.h"

size_t strnlen(const char* s, size_t n) {
  return bounded_length((const byte*)s, n);
}
