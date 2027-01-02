/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* fparseln(3) of <util.h>, written from its manual page: a line of a configuration file, with comments removed,
   continued lines joined and, on request, escapes removed. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <util.h>

ssize_t getline(char**, size_t*, FILE*); /* not declared by the SDK of iOS 4.2 */

/* An odd number of escape characters stands before p. */
static int escaped(const char* start, const char* p, char esc) {
  const char* q = p;

  if (!esc)
    return 0;

  while (q > start && q[-1] == esc)
    q--;
  return (p - q) & 1;
}

/* Removes the escape character before the kinds of characters that flags name. */
static size_t unescape(char* s, size_t len, const char* delim, int flags) {
  char esc = delim[0], con = delim[1], com = delim[2];
  size_t to = 0;

  for (size_t from = 0; from < len; from++) {
    if (s[from] == esc && from + 1 < len) {
      char c = s[from + 1];
      int flag = com && c == com   ? FPARSELN_UNESCCOMM
                 : con && c == con ? FPARSELN_UNESCCONT
                 : c == esc        ? FPARSELN_UNESCESC
                                   : FPARSELN_UNESCREST;

      if (!(flags & flag))
        s[to++] = esc;
      s[to++] = c;
      from++;
    } else {
      s[to++] = s[from];
    }
  }

  s[to] = 0;
  return to;
}

char* fparseln(FILE* fp, size_t* size, size_t* lineno, const char delimiters[3], int flags) {
  static const char defaults[3] = {'\\', '\\', '#'};
  const char* delim = delimiters ? delimiters : defaults;
  char *line = NULL, *out = NULL;
  size_t linecap = 0, len = 0;
  int more = 1;

  flockfile(fp);

  while (more) {
    more = 0;

    if (lineno)
      (*lineno)++; /* the attempt that finds the end of the file counts too */

    ssize_t n = getline(&line, &linecap, fp);

    if (n < 0)
      break;

    size_t s = n;
    int comment = 0;

    for (size_t i = 0; delim[2] && i < s; i++)
      if (line[i] == delim[2] && !escaped(line, line + i, delim[0])) {
        s = i;
        comment = 1;
        break;
      }

    if (s && line[s - 1] == '\n')
      s--;

    if (s && delim[1] && line[s - 1] == delim[1] && !escaped(line, line + s - 1, delim[0])) {
      s--;
      more = 1;
    }

    /* A line with nothing but a comment does not end a logical line, and alone it is not one. */
    if (comment && !s && !out) {
      more = 1;
      continue;
    }

    char* grown = realloc(out, len + s + 1);

    if (!grown) {
      free(out);
      out = NULL;
      break;
    }

    out = grown;
    memcpy(out + len, line, s);
    len += s;
    out[len] = 0;
  }

  funlockfile(fp);
  free(line);

  if (out && delim[0] && (flags & FPARSELN_UNESCALL))
    len = unescape(out, len, delim, flags);

  if (out && size)
    *size = len;
  return out;
}
