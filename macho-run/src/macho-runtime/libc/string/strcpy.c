/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* strcpy. */
#include "../libc-shared.h"
#include "copy.h"

char* strcpy(char* d, const char* s) {
  return copy_all(d, s, 0);
}
