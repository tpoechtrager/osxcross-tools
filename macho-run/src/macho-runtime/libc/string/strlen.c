/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* strlen. */
#include "../libc-shared.h"
#include "length.h"

size_t strlen(const char* s) {
  return string_length((const byte*)s);
}
