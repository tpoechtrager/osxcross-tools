/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* strncmp. */
#include "../libc-shared.h"
#include "string-compare.h"

int strncmp(const char* a, const char* b, size_t n) {
  return string_diff((const byte*)a, (const byte*)b, n);
}
