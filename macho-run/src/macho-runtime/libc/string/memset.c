/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* memset. */
#include "../libc-shared.h"
#include "set.h"

void* memset(void* d, int c, size_t n) {
#ifdef __x86_64__
  if (n > 128) {
    if (avx2_ready())
      TAIL_CALL set_avx2(d, c, n);
    TAIL_CALL set_large(d, c, n);
  }
#endif
  fill_bytes(d, (byte)c, n);
  return d;
}
