/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* memset_pattern16. */
#include "../libc-shared.h"
#include "pattern.h"

void memset_pattern16(void* d, const void* p, size_t n) {
  pattern_fill(d, p, n, 16);
}
