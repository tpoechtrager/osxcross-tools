/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The functions of Darwin's <regex.h> and <xlocale/_regex.h> on top of musl's TRE. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "musl/tre.h"

extern void* duplocale(void*);
extern void* newlocale(int, const char*, void*);
extern void* uselocale(void*);

/* A wide pattern is passed to the parser in an encoding like UTF-8, whatever the locale is: the parser only
   has to find the ASCII characters of the syntax. */
static size_t wide_encode(char* s, unsigned c) {
  if (c < 0x80) {
    s[0] = c;
    return 1;
  }
  int n = c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
  for (int i = n - 1; i > 0; i--, c >>= 6)
    s[i] = 0x80 | (c & 0x3f);
  s[0] = (0xff00 >> n & 0xff) | c;
  return n;
}

int __tre_wide_char(const char* s, wchar_t* wc) {
  unsigned c = (unsigned char)s[0];
  int n = c < 0x80 ? 1 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;

  if (n > 1)
    c &= 0x7f >> n;
  for (int i = 1; i < n; i++)
    c = c << 6 | (s[i] & 0x3f);
  *wc = c;
  return n;
}

/* Compiles the len bytes or wide characters of a pattern. With REG_PEND it ends at re_endp instead. */
static int compile(regex_t* preg, const char* bytes, const wchar_t* wide, size_t len, int cflags) {
  if (cflags & REG_PEND) {
    const char* end = preg->re_endp;
    if (!end || end < (wide ? (const char*)wide : bytes))
      return REG_INVARG;
    len = wide ? (size_t)((const wchar_t*)end - wide) : (size_t)(end - bytes);
  }
  if (len > (size_t)-1 / 8)
    return REG_ESPACE;

  /* The parser looks a few characters ahead. */
  char* copy = malloc((wide ? len * 4 : len) + 4);
  if (!copy)
    return REG_ESPACE;
  size_t n = 0;
  if (!wide) {
    memcpy(copy, bytes, len);
    n = len;
  } else {
    for (size_t i = 0; i < len; i++) {
      if ((unsigned)wide[i] > 0x10ffff) {
        free(copy);
        return REG_ILLSEQ;
      }
      n += wide_encode(copy + n, wide[i]);
    }
  }
  memset(copy + n, 0, 4);
  int r = __tre_compile(preg, copy, copy + n, cflags, wide != 0);
  free(copy);
  return r;
}

int regncomp(regex_t* restrict preg, const char* restrict pattern, size_t len, int cflags) {
  return compile(preg, pattern, 0, len, cflags & ~REG_PEND); /* as on macOS, len counts */
}

int regcomp(regex_t* restrict preg, const char* restrict pattern, int cflags) {
  return compile(preg, pattern, 0, cflags & REG_PEND ? 0 : strlen(pattern), cflags);
}

int regwncomp(regex_t* restrict preg, const wchar_t* restrict pattern, size_t len, int cflags) {
  return compile(preg, 0, pattern, len, cflags & ~REG_PEND);
}

int regwcomp(regex_t* restrict preg, const wchar_t* restrict pattern, int cflags) {
  return compile(preg, 0, pattern, cflags & REG_PEND ? 0 : wcslen(pattern), cflags);
}

/* The *_l variants keep the locale for the matching, which otherwise uses the locale of the time of the call.
   A null locale is the C locale, as on Darwin. */
static int compile_l(regex_t* preg, const char* bytes, const wchar_t* wide, size_t len, int cflags, void* loc) {
  void* own = loc ? duplocale(loc) : newlocale(0x3f /* LC_ALL_MASK */, "C", 0);

  if (!own)
    return REG_ESPACE;
  void* old = uselocale(own);
  int r = compile(preg, bytes, wide, len, cflags);
  uselocale(old);
  if (r)
    freelocale(own);
  else
    ((tre_tnfa_t*)preg->re_g)->locale = own;
  return r;
}

int regncomp_l(regex_t* restrict preg, const char* restrict pattern, size_t len, int cflags, void* restrict loc) {
  return compile_l(preg, pattern, 0, len, cflags & ~REG_PEND, loc);
}

int regcomp_l(regex_t* restrict preg, const char* restrict pattern, int cflags, void* restrict loc) {
  return compile_l(preg, pattern, 0, cflags & REG_PEND ? 0 : strlen(pattern), cflags, loc);
}

int regwncomp_l(regex_t* restrict preg, const wchar_t* restrict pattern, size_t len, int cflags, void* restrict loc) {
  return compile_l(preg, 0, pattern, len, cflags & ~REG_PEND, loc);
}

int regwcomp_l(regex_t* restrict preg, const wchar_t* restrict pattern, int cflags, void* restrict loc) {
  return compile_l(preg, 0, pattern, cflags & REG_PEND ? 0 : wcslen(pattern), cflags, loc);
}

/* len: -1 for a text that ends at its NUL, else the length of regnexec. REG_STARTEND starts the text at
   pmatch[0].rm_so; its end is rm_eo for regexec, and len bytes further for regnexec, as on macOS. */
static int execute(const regex_t* preg, const char* bytes, const wchar_t* wide, long long len, size_t nmatch,
                   regmatch_t pmatch[], int eflags, void* loc) {
  if (preg->re_magic != REGEX_MAGIC || !preg->re_g)
    return REG_BADPAT;

  struct regex_input in = {bytes, wide, len, 0};
  if (eflags & REG_STARTEND) {
    long long so = pmatch[0].rm_so, eo = pmatch[0].rm_eo;
    if (so < 0 || (len < 0 && eo < so))
      return REG_INVARG;
    if (len < 0)
      in.len = eo - so;
    in.base = so;
    if (wide)
      in.wide += so;
    else
      in.bytes += so;
  }

  if (!loc)
    loc = ((const tre_tnfa_t*)preg->re_g)->locale;
  void* old = loc ? uselocale(loc) : 0;
  int r = __tre_match(preg, &in, nmatch, pmatch, eflags);
  if (loc)
    uselocale(old);
  return r;
}

int regexec(const regex_t* restrict preg, const char* restrict s, size_t nmatch, regmatch_t pmatch[restrict],
            int eflags) {
  return execute(preg, s, 0, -1, nmatch, pmatch, eflags, 0);
}

int regnexec(const regex_t* restrict preg, const char* restrict s, size_t len, size_t nmatch,
             regmatch_t pmatch[restrict], int eflags) {
  return execute(preg, s, 0, len, nmatch, pmatch, eflags, 0);
}

int regwexec(const regex_t* restrict preg, const wchar_t* restrict s, size_t nmatch, regmatch_t pmatch[restrict],
             int eflags) {
  return execute(preg, 0, s, -1, nmatch, pmatch, eflags, 0);
}

int regwnexec(const regex_t* restrict preg, const wchar_t* restrict s, size_t len, size_t nmatch,
              regmatch_t pmatch[restrict], int eflags) {
  return execute(preg, 0, s, len, nmatch, pmatch, eflags, 0);
}

int regwnexec_l(const regex_t* restrict preg, const wchar_t* restrict s, size_t len, size_t nmatch,
                regmatch_t pmatch[restrict], int eflags, void* restrict loc) {
  return execute(preg, 0, s, len, nmatch, pmatch, eflags, loc);
}

/* The texts and names of macOS 26, by error number. */
static const struct {
  const char* name;
  const char* text;
} errors[] = {
    {0, 0},
    {"REG_NOMATCH", "regexec() failed to match"},
    {"REG_BADPAT", "invalid regular expression"},
    {"REG_ECOLLATE", "invalid collating element"},
    {"REG_ECTYPE", "invalid character class"},
    {"REG_EESCAPE", "trailing backslash (\\)"},
    {"REG_ESUBREG", "invalid backreference number"},
    {"REG_EBRACK", "brackets ([ ]) not balanced"},
    {"REG_EPAREN", "parentheses not balanced"},
    {"REG_EBRACE", "braces not balanced"},
    {"REG_BADBR", "invalid repetition count(s)"},
    {"REG_ERANGE", "invalid character range"},
    {"REG_ESPACE", "out of memory"},
    {"REG_BADRPT", "repetition-operator operand invalid"},
    {"REG_EMPTY", "empty (sub)expression"},
    {"REG_ASSERT", "\"can't happen\" -- you found a bug"},
    {"REG_INVARG", "invalid argument to regex routine"},
    {"REG_ILLSEQ", "illegal byte sequence"},
};
#define NERRORS (int)(sizeof errors / sizeof *errors)

size_t regerror(int e, const regex_t* restrict preg, char* restrict buf, size_t size) {
  char tmp[16];
  const char* s = tmp;

  if (e == REG_ATOI) { /* the number of the name at re_endp */
    int n = 0;
    for (int i = 1; i < NERRORS; i++)
      if (!strcmp(errors[i].name, preg->re_endp))
        n = i;
    snprintf(tmp, sizeof tmp, "%d", n);
  } else if (e & REG_ITOA) {
    int n = e & ~REG_ITOA;
    if (n > 0 && n < NERRORS)
      s = errors[n].name;
    else
      snprintf(tmp, sizeof tmp, "REG_0x%x", n);
  } else {
    s = e > 0 && e < NERRORS ? errors[e].text : "*** unknown regexp error code ***";
  }

  size_t len = strlen(s) + 1;
  if (size) {
    size_t n = len < size ? len : size;
    memcpy(buf, s, n - 1);
    buf[n - 1] = 0;
  }
  return len;
}
