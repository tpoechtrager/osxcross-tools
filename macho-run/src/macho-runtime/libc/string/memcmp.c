/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* memcmp. */
#include "../libc-shared.h"
#include "compare.h"

int memcmp(const void* a, const void* b, size_t n) {
  return compare_bytes(a, b, n);
}
