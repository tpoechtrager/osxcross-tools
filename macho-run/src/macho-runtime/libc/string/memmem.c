/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* memmem. */
#include "../libc-shared.h"
#include "search.h"

void* memmem(const void* h, size_t hl, const void* n, size_t nl) {
  if (!nl) /* Darwin: NULL, not the haystack */
    return NULL;
  return (void*)search_span(h, hl, n, nl);
}
