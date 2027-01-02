/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* stpcpy. */
#include "../libc-shared.h"
#include "copy.h"

char* stpcpy(char* d, const char* s) {
  return copy_all(d, s, 1);
}
