/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* fnmatch with the flags of Darwin (FNM_NOESCAPE, FNM_PATHNAME, FNM_PERIOD, FNM_LEADING_DIR, FNM_CASEFOLD): the
   characters, classes and ranges are those of the locale. * backtracks to the last star only, as in FreeBSD's fnmatch. A
   pattern with a bracket that has no end, an unknown class or a \ as its last character returns 2, once a character is
   left to match, as on macOS. */
#include <string.h>
#include <wchar.h>
#include <wctype.h>

#define NOMATCH 1
#define INVALID 2
#define NOESCAPE 0x01
#define PATHNAME 0x02
#define PERIOD 0x04
#define LEADING_DIR 0x08
#define CASEFOLD 0x10

/* The character at *S; *S moves behind it. A byte that starts no character counts as one. */
static wchar_t next_char(const char** s) {
  mbstate_t state;
  wchar_t c;
  size_t n;

  if (!(**s & 0x80))
    return (unsigned char)*(*s)++;

  memset(&state, 0, sizeof state);
  n = mbrtowc(&c, *s, 4, &state);

  if (n == (size_t)-1 || n == (size_t)-2)
    return (unsigned char)*(*s)++;
  *s += n;
  return c;
}

static wchar_t fold(wchar_t c, int flags) {
  return flags & CASEFOLD ? (wchar_t)towlower((wint_t)c) : c;
}

static int not_after(wchar_t a, wchar_t b) {
  wchar_t s[2] = {a, 0}, t[2] = {b, 0};

  return a == b || wcscoll(s, t) <= 0;
}

/* [:class:], [=c=] and [.c.] at *PAT (after the first [). The name must end with KIND and ]. */
static const char* named(const char** pat, char kind, size_t* len) {
  const char *name = *pat + 1, *end = name;

  while (*end && !(end[0] == kind && end[1] == ']'))
    end++;
  if (!*end)
    return NULL;
  *len = (size_t)(end - name);
  *pat = end + 2;
  return name;
}

/* An end of a range: a character or [.c.]. 0 if it is invalid. */
static int range_end(const char** pat, int flags, wchar_t* c) {
  const char* p = *pat;

  if (p[0] == '[' && p[1] == '.') {
    size_t len;
    const char* name;

    p++;
    name = named(&p, '.', &len);
    if (!name || !len)
      return 0;
    *c = next_char(&name);
    if (name != p - 2)
      return 0;
  } else {
    if (*p == '\\' && !(flags & NOESCAPE) && p[1])
      p++;
    if (!*p)
      return 0;
    *c = next_char(&p);
  }

  *pat = p;
  return 1;
}

/* The bracket at *PAT (after the [): 0 matches, else NOMATCH or INVALID. *PAT moves past the ]. */
static int bracket(const char** pat, wchar_t c, int flags) {
  const char* p = *pat;
  int negate = *p == '!' || *p == '^', ok = 0;
  wchar_t folded = fold(c, flags);

  if (negate)
    p++;

  for (int first = 1; first || *p != ']'; first = 0) {
    wchar_t lo, hi;

    if (!*p)
      return INVALID;
    if (*p == '/' && (flags & PATHNAME))
      return NOMATCH;

    if (p[0] == '[' && (p[1] == ':' || p[1] == '=')) {
      const char kind = p[1];
      char text[32];
      size_t len;
      const char* name;

      p++;
      name = named(&p, kind, &len);
      if (!name || !len || len >= sizeof text)
        return INVALID;

      if (kind == ':') {
        wctype_t type;

        memcpy(text, name, len);
        text[len] = 0;
        type = wctype(text);
        if (!type)
          return INVALID;
        if (iswctype((wint_t)folded, type))
          ok = 1;
      } else {
        lo = next_char(&name);
        if (name != p - 2)
          return INVALID;
        if (fold(lo, flags) == folded)
          ok = 1;
      }

      continue;
    }

    if (!range_end(&p, flags, &lo))
      return INVALID;
    hi = lo;

    if (*p == '-' && p[1] && p[1] != ']') {
      p++;
      if (!range_end(&p, flags, &hi))
        return INVALID;
    }

    lo = fold(lo, flags);
    hi = fold(hi, flags);

    if (lo == hi ? lo == folded : not_after(lo, folded) && not_after(folded, hi))
      ok = 1;
  }

  *pat = p + 1;
  return ok != negate ? 0 : NOMATCH;
}

int fnmatch(const char* pattern, const char* string, int flags) {
  const char* str0 = string;
  const char *bt_pat = 0, *bt_str = 0;

  for (;;) {
    const char sc = *string;
    const int hidden =
        sc == '.' && (flags & PERIOD) && (string == str0 || ((flags & PATHNAME) && string[-1] == '/'));
    wchar_t c = next_char(&pattern);

    switch (c) {
      case 0:
        if (!sc || ((flags & LEADING_DIR) && sc == '/'))
          return 0;
        goto backtrack;
      case '?':
        if (!sc || (sc == '/' && (flags & PATHNAME)) || hidden)
          goto backtrack;
        next_char(&string);
        break;
      case '*':
        while (*pattern == '*')
          pattern++;
        if (hidden)
          goto backtrack;
        if (!*pattern) {
          if (flags & PATHNAME)
            return (flags & LEADING_DIR) || !strchr(string, '/') ? 0 : NOMATCH;
          return 0;
        }
        if (*pattern == '/' && (flags & PATHNAME)) {
          string = strchr(string, '/');
          if (!string)
            return NOMATCH;
          break;
        }
        bt_pat = pattern;
        bt_str = string;
        break;
      case '[': {
        const char* s = string;
        int r;

        if (!sc || (sc == '/' && (flags & PATHNAME)) || hidden)
          goto backtrack;
        r = bracket(&pattern, next_char(&s), flags);
        if (r == INVALID)
          return INVALID;
        if (r)
          goto backtrack;
        string = s;
        break;
      }
      case '\\':
        if (!(flags & NOESCAPE)) {
          if (!*pattern)
            return INVALID;
          c = next_char(&pattern);
        }
        /* fall through */
      default: {
        const char* s = string;

        if (!sc || fold(c, flags) != fold(next_char(&s), flags))
          goto backtrack;
        string = s;
        break;
      }
    }
    continue;

  backtrack:
    /* Let the last * take one more character, unless that is a / with FNM_PATHNAME. */
    if (!bt_pat || !*bt_str || (*bt_str == '/' && (flags & PATHNAME)))
      return NOMATCH;
    next_char(&bt_str);
    pattern = bt_pat;
    string = bt_str;
  }
}
