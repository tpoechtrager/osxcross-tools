/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* bcmp. The same result as memcmp, as on Darwin: the difference of the first differing bytes. */
#include "../libc-shared.h"
#include <strings.h>
#include "compare.h"

int bcmp(const void* a, const void* b, size_t n) {
  return compare_bytes(a, b, n);
}
