/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The printf and scanf engines (libc/stdio/vformat.c, libc/stdio/scanf.c) parse a wide format as a narrow copy with one byte for
   every wide character, so that both widths share the parser. Literal text and the characters of a %[ set are read
   from the wide format at the same position. */
#include <stddef.h>
#include <stdlib.h>

extern int iswspace(int);

/* The copy of wf, in local if it fits, else allocated (NULL if that fails). A character above 127 becomes the byte
   0x80, which means nothing to the parsers; with spaces, a wide space becomes ' '. */
static inline char* mrun_narrow_format(const int* wf, char* local, size_t nlocal, int spaces) {
  size_t n = 0, i;
  char* f = local;

  while (wf[n])
    n++;

  if (n >= nlocal && !(f = malloc(n + 1)))
    return NULL;

  for (i = 0; i <= n; i++)
    f[i] = (unsigned)wf[i] < 128 ? (char)wf[i] : spaces && iswspace(wf[i]) ? ' ' : (char)0x80;
  return f;
}
