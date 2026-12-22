/* fnmatch with the flags of Darwin (FNM_NOESCAPE, FNM_PATHNAME, FNM_PERIOD, FNM_LEADING_DIR, FNM_CASEFOLD), the
   algorithm of FreeBSD's fnmatch for single-byte characters: * backtracks to the last star only. A bracket without
   its closing ] matches a literal [. */
#include <ctype.h>
#include <string.h>

#define NOMATCH 1
#define NOESCAPE 0x01
#define PATHNAME 0x02
#define PERIOD 0x04
#define LEADING_DIR 0x08
#define CASEFOLD 0x10

static int fold(int c, int flags) {
  return flags & CASEFOLD ? tolower(c) : c;
}

/* The bracket at *PAT (after the [): 1 matches, 0 does not, -1 not a bracket expression. *PAT moves past the ]. */
static int bracket(const char** pat, int c, int flags) {
  const char* p = *pat;
  int negate = *p == '!' || *p == '^', ok = 0;

  if (negate)
    p++;
  c = fold((unsigned char)c, flags);
  for (int first = 1; first || *p != ']'; first = 0) {
    int lo, hi;

    if (!*p)
      return -1;
    if (*p == '/' && (flags & PATHNAME))
      return -1;
    if (*p == '\\' && !(flags & NOESCAPE) && p[1])
      p++;
    lo = (unsigned char)*p++;
    hi = lo;
    if (*p == '-' && p[1] && p[1] != ']') {
      p++;
      if (*p == '\\' && !(flags & NOESCAPE) && p[1])
        p++;
      hi = (unsigned char)*p++;
    }
    lo = fold(lo, flags);
    hi = fold(hi, flags);
    if (lo <= c && c <= hi)
      ok = 1;
  }
  *pat = p + 1;
  return ok != negate;
}

int fnmatch(const char* pattern, const char* string, int flags) {
  const char* str0 = string;
  const char *bt_pat = 0, *bt_str = 0;

  for (;;) {
    const char* p = pattern;
    int c = (unsigned char)*pattern++, sc = (unsigned char)*string;

    switch (c) {
      case 0:
        if ((flags & LEADING_DIR) && sc == '/')
          return 0;
        if (!sc)
          return 0;
        goto backtrack;
      case '?':
        if (!sc || (sc == '/' && (flags & PATHNAME)))
          goto backtrack;
        if (sc == '.' && (flags & PERIOD) &&
            (string == str0 || ((flags & PATHNAME) && string[-1] == '/')))
          goto backtrack;
        string++;
        break;
      case '*':
        while (*pattern == '*')
          pattern++;
        if (sc == '.' && (flags & PERIOD) && (string == str0 || ((flags & PATHNAME) && string[-1] == '/')))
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
        if (!sc || (sc == '/' && (flags & PATHNAME)))
          goto backtrack;
        if (sc == '.' && (flags & PERIOD) && (string == str0 || ((flags & PATHNAME) && string[-1] == '/')))
          goto backtrack;
        int r = bracket(&pattern, sc, flags);
        if (r < 0) { /* a literal [ */
          pattern = p + 1;
          if (sc != '[')
            goto backtrack;
        } else if (!r)
          goto backtrack;
        string++;
        break;
      }
      case '\\':
        if (!(flags & NOESCAPE)) {
          c = (unsigned char)*pattern;
          if (c)
            pattern++;
          else
            c = '\\';
        }
        /* fall through */
      default:
        if (fold(c, flags) != fold(sc, flags))
          goto backtrack;
        string++;
        break;
    }
    continue;

  backtrack:
    /* Let the last * take one more character, unless that is a / with FNM_PATHNAME. */
    if (!bt_pat || !*bt_str || (*bt_str == '/' && (flags & PATHNAME)))
      return NOMATCH;
    pattern = bt_pat;
    string = ++bt_str;
  }
}
