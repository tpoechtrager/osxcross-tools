/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* strncpy. */
#include "../libc-shared.h"
#include "copy.h"
#include "set.h"

char* strncpy(char* d, const char* s, size_t n) {
  size_t len = copy_string(d, s, n);

  if (len < n) /* the NUL is written; the rest is zero as well */
    fill_bytes((byte*)d + len + 1, 0, n - len - 1);
  return d;
}
