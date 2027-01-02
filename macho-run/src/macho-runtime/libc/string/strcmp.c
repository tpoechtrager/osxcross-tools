/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* strcmp. The difference of the bytes, as on macOS 26 (Clang folds calls with constant arguments to -1, 0 or 1). */
#include "../libc-shared.h"
#include "string-compare.h"

int strcmp(const char* a, const char* b) {
  return string_diff((const byte*)a, (const byte*)b, SIZE_MAX);
}
