/* A small iconv for UTF-8, UTF-16, UTF-32, ISO-8859-1 and ASCII, with the libiconv interface of Darwin
   (iconv_open, iconv, iconv_close, and the libiconv_* names of the GNU library that libstdc++ links). The
   names are not case sensitive. A suffix //TRANSLIT replaces a character that the target cannot hold with
   a similar one (see translit) or '?', and //IGNORE skips invalid input and unencodable characters.
   As on macOS 26, "UTF-16" and "UTF-32" write a byte order mark and big endian, read a byte order mark and
   assume big endian without one; "UCS-2" and "UCS-4" are big endian without a mark. WCHAR_T is UTF-32LE. */
#include <errno.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

int _libiconv_version = 0x010B;

enum { UTF8, UTF16, UTF16LE, UTF16BE, UTF32, UTF32LE, UTF32BE, LATIN1, ASCII, NENC };

static const struct {
  const char* name;
  int enc;
} names[] = {{"UTF-8", UTF8},          {"UTF8", UTF8},          {"UTF-16", UTF16},
             {"UTF16", UTF16},         {"UCS-2", UTF16BE},        {"UTF-16LE", UTF16LE},
             {"UTF-16BE", UTF16BE},    {"UCS-2LE", UTF16LE},    {"UCS-2BE", UTF16BE},
             {"UTF-32", UTF32},        {"UTF32", UTF32},        {"UCS-4", UTF32BE},
             {"UTF-32LE", UTF32LE},    {"UTF-32BE", UTF32BE},   {"UCS-4LE", UTF32LE},
             {"UCS-4BE", UTF32BE},     {"WCHAR_T", UTF32LE},    {"ISO-8859-1", LATIN1},
             {"ISO_8859-1", LATIN1},   {"ISO8859-1", LATIN1},   {"LATIN1", LATIN1},
             {"L1", LATIN1},           {"ASCII", ASCII},        {"US-ASCII", ASCII},
             {"ANSI_X3.4-1968", ASCII}, {"646", ASCII}};

struct cd {
  int from, to;
  int translit, ignore;
  int from_order; /* UTF-16 and UTF-32 input: 0 not known yet, 1 little endian, 2 big endian */
  int bom_written;
};

static int upper(int c) {
  return c >= 'a' && c <= 'z' ? c - 32 : c;
}

/* The encoding of a name without its suffixes, or -1. */
static int find_enc(const char* n, size_t len) {
  for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
    size_t k = 0;

    while (k < len && names[i].name[k] && upper((unsigned char)n[k]) == names[i].name[k])
      k++;
    if (k == len && !names[i].name[k])
      return names[i].enc;
  }
  return -1;
}

/* The encoding of "NAME//SUFFIX//SUFFIX"; the suffixes set the flags. */
static int parse(const char* s, int* translit, int* ignore) {
  size_t len = 0;
  const char* p;

  while (s[len] && !(s[len] == '/' && s[len + 1] == '/'))
    len++;
  for (p = s + len; *p == '/' && p[1] == '/';) {
    const char* q = p + 2;
    size_t k = 0;

    while (q[k] && q[k] != '/')
      k++;
    if (k == 8 && !memcmp(q, "TRANSLIT", 8))
      *translit = 1;
    else if (k == 6 && !memcmp(q, "IGNORE", 6))
      *ignore = 1;
    p = q + k;
  }
  return find_enc(s, len);
}

void* libiconv_open(const char* to, const char* from) {
  struct cd* cd;
  int t = 0, f = 0, skip1 = 0, skip2 = 0, te, fe;

  fe = parse(from, &skip1, &skip2);
  te = parse(to, &t, &f);
  if (fe < 0 || te < 0) {
    errno = EINVAL;
    return (void*)-1;
  }
  cd = calloc(1, sizeof *cd);
  if (!cd)
    return (void*)-1;
  cd->from = fe;
  cd->to = te;
  cd->translit = t;
  cd->ignore = f;
  return cd;
}

void* iconv_open(const char* to, const char* from) {
  return libiconv_open(to, from);
}

int libiconv_close(void* cd) {
  if (!cd || cd == (void*)-1) {
    errno = EBADF;
    return -1;
  }
  free(cd);
  return 0;
}

int iconv_close(void* cd) {
  return libiconv_close(cd);
}

#define OK 0
#define SHORT 1   /* the input ends inside a character */
#define BAD 2     /* invalid; *used bytes to skip */
#define SKIP 3    /* a byte order mark: no character */

static unsigned rd16(const unsigned char* p, int be) {
  return be ? p[0] << 8 | p[1] : p[1] << 8 | p[0];
}

static unsigned rd32(const unsigned char* p, int be) {
  return be ? (unsigned)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3] : (unsigned)p[3] << 24 | p[2] << 16 | p[1] << 8 | p[0];
}

static int dec_utf8(const unsigned char* p, size_t n, unsigned* cp, size_t* used) {
  unsigned char b = p[0];
  size_t need, i;
  unsigned char lo = 0x80, hi = 0xbf;
  unsigned c;

  *used = 1;
  if (b < 0x80) {
    *cp = b;
    return OK;
  }
  if (b >= 0xc2 && b <= 0xdf) {
    need = 1;
    c = b & 0x1f;
  } else if (b >= 0xe0 && b <= 0xef) {
    need = 2;
    c = b & 0x0f;
    if (b == 0xe0)
      lo = 0xa0;
    if (b == 0xed)
      hi = 0x9f;
  } else if (b >= 0xf0 && b <= 0xf4) {
    need = 3;
    c = b & 0x07;
    if (b == 0xf0)
      lo = 0x90;
    if (b == 0xf4)
      hi = 0x8f;
  } else
    return BAD;
  for (i = 1; i <= need; i++) {
    if (i >= n)
      return SHORT;
    if (p[i] < lo || p[i] > hi)
      return BAD;
    c = c << 6 | (p[i] & 0x3f);
    lo = 0x80;
    hi = 0xbf;
  }
  *used = need + 1;
  *cp = c;
  return OK;
}

static int dec_utf16(struct cd* cd, int enc, const unsigned char* p, size_t n, unsigned* cp, size_t* used) {
  int be = enc == UTF16BE || (enc == UTF16 && cd->from_order != 1);
  unsigned u;

  if (n < 2)
    return SHORT;
  u = rd16(p, be);
  if (enc == UTF16 && !cd->from_order) {
    if (u == 0xfeff || u == 0xfffe) {
      cd->from_order = u == 0xfeff ? 2 : 1;
      *used = 2;
      return SKIP;
    }
    cd->from_order = 2;
  }
  *used = 2;
  if (u >= 0xdc00 && u <= 0xdfff)
    return BAD;
  if (u >= 0xd800 && u <= 0xdbff) {
    unsigned v;

    if (n < 4)
      return SHORT;
    v = rd16(p + 2, be);
    if (v < 0xdc00 || v > 0xdfff)
      return BAD;
    *used = 4;
    *cp = 0x10000 + ((u - 0xd800) << 10) + (v - 0xdc00);
    return OK;
  }
  *cp = u;
  return OK;
}

static int dec_utf32(struct cd* cd, int enc, const unsigned char* p, size_t n, unsigned* cp, size_t* used) {
  int be = enc == UTF32BE || (enc == UTF32 && cd->from_order != 1);
  unsigned u;

  if (n < 4)
    return SHORT;
  u = rd32(p, be);
  if (enc == UTF32 && !cd->from_order) {
    if (u == 0xfeff || u == 0xfffe0000u) {
      cd->from_order = u == 0xfeff ? 2 : 1;
      *used = 4;
      return SKIP;
    }
    cd->from_order = 2;
  }
  *used = 4;
  if (u > 0x10ffff || (u >= 0xd800 && u <= 0xdfff))
    return BAD;
  *cp = u;
  return OK;
}

static int decode(struct cd* cd, const unsigned char* p, size_t n, unsigned* cp, size_t* used) {
  switch (cd->from) {
    case UTF8:
      return dec_utf8(p, n, cp, used);
    case UTF16:
    case UTF16LE:
    case UTF16BE:
      return dec_utf16(cd, cd->from, p, n, cp, used);
    case UTF32:
    case UTF32LE:
    case UTF32BE:
      return dec_utf32(cd, cd->from, p, n, cp, used);
    case LATIN1:
      *used = 1;
      *cp = p[0];
      return OK;
    default:
      *used = 1;
      *cp = p[0];
      return p[0] < 0x80 ? OK : BAD;
  }
}

static void wr16(unsigned char* o, unsigned v, int be) {
  o[be ? 0 : 1] = (unsigned char)(v >> 8);
  o[be ? 1 : 0] = (unsigned char)v;
}

static void wr32(unsigned char* o, unsigned v, int be) {
  for (int i = 0; i < 4; i++)
    o[be ? 3 - i : i] = (unsigned char)(v >> 8 * i);
}

/* The bytes of cp in o (at most 4); the length, or 0 if the target has no such character. */
static size_t encode(int enc, unsigned cp, unsigned char* o) {
  size_t n = 0;
  int be = enc == UTF16BE || enc == UTF32BE || enc == UTF16 || enc == UTF32;

  switch (enc) {
    case UTF8:
      if (cp >= 0xd800 && cp <= 0xdfff)
        return 0;
      if (cp < 0x80) {
        o[0] = (unsigned char)cp;
        return 1;
      }
      if (cp < 0x800) {
        o[0] = (unsigned char)(0xc0 | cp >> 6);
        o[1] = (unsigned char)(0x80 | (cp & 0x3f));
        return 2;
      }
      if (cp < 0x10000) {
        o[0] = (unsigned char)(0xe0 | cp >> 12);
        o[1] = (unsigned char)(0x80 | (cp >> 6 & 0x3f));
        o[2] = (unsigned char)(0x80 | (cp & 0x3f));
        return 3;
      }
      o[0] = (unsigned char)(0xf0 | cp >> 18);
      o[1] = (unsigned char)(0x80 | (cp >> 12 & 0x3f));
      o[2] = (unsigned char)(0x80 | (cp >> 6 & 0x3f));
      o[3] = (unsigned char)(0x80 | (cp & 0x3f));
      return 4;
    case UTF16:
    case UTF16LE:
    case UTF16BE:
      if (cp >= 0xd800 && cp <= 0xdfff)
        return 0;
      if (cp < 0x10000) {
        wr16(o + n, cp, be);
        return n + 2;
      }
      cp -= 0x10000;
      wr16(o + n, 0xd800 + (cp >> 10), be);
      wr16(o + n + 2, 0xdc00 + (cp & 0x3ff), be);
      return n + 4;
    case UTF32:
    case UTF32LE:
    case UTF32BE:
      if (cp >= 0xd800 && cp <= 0xdfff)
        return 0;
      wr32(o + n, cp, be);
      return n + 4;
    case LATIN1:
      if (cp > 0xff)
        return 0;
      o[0] = (unsigned char)cp;
      return 1;
    default:
      if (cp > 0x7f)
        return 0;
      o[0] = (unsigned char)cp;
      return 1;
  }
}

/* What //TRANSLIT writes for a character that the target lacks. macOS 26 writes "a for U+00E4; the other
   letters with a diaeresis follow that, ss is the usual one for U+00DF. */
static const char* translit(unsigned cp) {
  switch (cp) {
    case 0xc4: return "\"A";
    case 0xcb: return "\"E";
    case 0xcf: return "\"I";
    case 0xd6: return "\"O";
    case 0xdc: return "\"U";
    case 0xdf: return "ss";
    case 0xe4: return "\"a";
    case 0xeb: return "\"e";
    case 0xef: return "\"i";
    case 0xf6: return "\"o";
    case 0xfc: return "\"u";
    case 0xff: return "\"y";
  }
  return "?";
}

size_t libiconv(void* h, char** in, size_t* inleft, char** out, size_t* outleft) {
  struct cd* cd = h;
  size_t irreversible = 0;

  if (!cd || cd == (void*)-1) {
    errno = EBADF;
    return (size_t)-1;
  }
  if (!in || !*in) { /* reset the shift state */
    cd->from_order = 0;
    cd->bom_written = 0;
    return 0;
  }
  while (*inleft) {
    unsigned cp = 0;
    size_t used = 0, n;
    unsigned char buf[8];
    int r = decode(cd, (const unsigned char*)*in, *inleft, &cp, &used);

    if (r == SHORT) {
      errno = EINVAL;
      return (size_t)-1;
    }
    if (r == BAD && !cd->ignore) {
      errno = EILSEQ;
      return (size_t)-1;
    }
    if (r == BAD || r == SKIP) {
      *in += used;
      *inleft -= used;
      continue;
    }
    if (!cd->bom_written && (cd->to == UTF16 || cd->to == UTF32)) {
      /* The byte order mark goes out on its own: it stays when the character does not fit. */
      size_t k = encode(cd->to, 0xfeff, buf);

      if (k > *outleft) {
        errno = E2BIG;
        return (size_t)-1;
      }
      memcpy(*out, buf, k);
      *out += k;
      *outleft -= k;
    }
    cd->bom_written = 1;
    n = encode(cd->to, cp, buf);
    if (!n) {
      if (cd->translit) {
        const char* t = translit(cp);

        n = 0;
        for (; *t; t++)
          n += encode(cd->to, (unsigned char)*t, buf + n);
        irreversible++;
      } else if (cd->ignore) {
        *in += used;
        *inleft -= used;
        continue;
      } else {
        errno = EILSEQ;
        return (size_t)-1;
      }
    }
    if (n > *outleft) {
      errno = E2BIG;
      return (size_t)-1;
    }
    memcpy(*out, buf, n);
    *out += n;
    *outleft -= n;
    *in += used;
    *inleft -= used;
  }
  return irreversible;
}

size_t iconv(void* cd, char** in, size_t* inleft, char** out, size_t* outleft) {
  return libiconv(cd, in, inleft, out, outleft);
}
