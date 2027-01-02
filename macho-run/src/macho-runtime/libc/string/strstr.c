/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* strstr. The haystack is searched in spans, so that a match near the start of a long string costs no walk to its
   end. */
#include "../libc-shared.h"
#include "find-char.h"
#include "length.h"
#include "search.h"

char* strstr(const char* haystack, const char* needle) {
  const byte* p = (const byte*)needle;

  if (!*p)
    return (char*)haystack;

  const byte* h = find_char((const byte*)haystack, *p);

  if (!h || !p[1])
    return (char*)h;

  size_t m = string_length(p);
  /* The windows overlap by m-1 bytes, so that no match is lost. Each step advances by at least m, which pays for the
     factorization of the needle. */
  size_t step = m < 256 ? 256 : m;
  size_t limit = step > SIZE_MAX - (m - 1) ? SIZE_MAX : step + (m - 1);

  for (;;) {
    size_t n = bounded_length(h, limit);
    const byte* match = search_span(h, n, p, m);

    if (match || n < limit)
      return (char*)match;
    h += step;
  }
}
