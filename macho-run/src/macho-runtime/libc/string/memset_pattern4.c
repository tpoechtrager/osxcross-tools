/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* memset_pattern4. */
#include "../libc-shared.h"
#include "pattern.h"

void memset_pattern4(void* d, const void* p, size_t n) {
  pattern_fill(d, p, n, 4);
}
