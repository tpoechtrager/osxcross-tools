/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The code sets of iconv.c beyond the Unicode forms and ASCII: the tables of iconv-tables.h (single and multibyte),
   ISO-2022-JP and -KR, and UTF-7. Included by iconv.c only. */
#include <stdint.h>

/* A two byte code of the table rows: lead byte and the trail bytes from first on. */
struct iconv_row {
  uint8_t lead, first;
  uint16_t count;
  uint32_t offset; /* into iconv_pool */
};
struct iconv_pair {
  uint16_t a, b;
};
struct iconv_code {
  uint32_t a, b;
};
/* Four byte codes of GB18030 with consecutive code points: the number of the first code among all four byte
   codes. */
struct iconv_run {
  uint32_t linear;
  uint16_t cp, count;
};
/* A replacement: a string in iconv_repl_chars that ends with 0. A character can have several. */
struct iconv_repl {
  uint16_t cp, offset;
};
struct iconv_table {
  const uint16_t* high; /* bytes 0x80 to 0xFF */
  const struct iconv_row* two;
  uint16_t ntwo;
  const struct iconv_row* three; /* 0x8F and two bytes (EUC-JP) */
  uint16_t nthree;
  const struct iconv_pair* astral; /* code and low half of a code point of plane 2 */
  uint16_t nastral;
  const struct iconv_run* runs;
  uint16_t nruns;
  /* Where encoding differs from the inverse of decoding: not encodable, other bytes, or longer ones. */
  const uint16_t* none;
  uint16_t nnone;
  const struct iconv_pair* pairs;
  uint16_t npairs;
  const struct iconv_code* wide;
  uint16_t nwide;
  uint8_t rule, flags;
};

#include "iconv-tables.h"

#define RULE_NONE 0
#define RULE_SINGLE 1   /* a replacement whose characters the code set has */
#define RULE_QUESTION 2 /* a replacement of one character, '?' for a longer one */
#define SJIS_ROMAN 1    /* 0x5C is U+00A5 and 0x7E is U+203E */
#define NO_DEL 2        /* 0x7F is not a character */

#define OK 0
#define SHORT 1    /* the input ends inside a character */
#define BAD 2      /* invalid; *used bytes to skip */
#define SKIP 3     /* a byte order mark or a shift sequence: no character */
#define UNMAPPED 4 /* a well formed character without a mapping; *used is its length */

enum {
  UTF8,
  UTF16,
  UTF16LE,
  UTF16BE,
  UTF32,
  UTF32LE,
  UTF32BE,
  ASCII,
  ISO2022JP,
  ISO2022KR,
  UTF7,
  UTF8MAC, /* UTF-8 in the decomposed form of HFS+ file names */
  TABLES /* TABLES + an index of iconv_tables */
};
#define TABLE(t) (TABLES + T_##t)
#define COUNT_OF(a) (sizeof(a) / sizeof *(a))

#define NO_CP 0xffffffffu

static unsigned row_lookup(const struct iconv_row* rows, unsigned n, unsigned lead, unsigned trail) {
  unsigned lo = 0, hi = n;

  while (lo < hi) {
    unsigned m = (lo + hi) / 2;

    if (rows[m].lead < lead)
      lo = m + 1;
    else
      hi = m;
  }
  if (lo == n || rows[lo].lead != lead || trail < rows[lo].first || trail - rows[lo].first >= rows[lo].count)
    return 0xffff;
  return iconv_pool[rows[lo].offset + trail - rows[lo].first];
}

/* The index of a in a sorted array of pairs, or -1. */
static int find_pair(const struct iconv_pair* p, unsigned n, unsigned a) {
  unsigned lo = 0, hi = n;

  while (lo < hi) {
    unsigned m = (lo + hi) / 2;

    if (p[m].a < a)
      lo = m + 1;
    else
      hi = m;
  }
  return lo < n && p[lo].a == a ? (int)lo : -1;
}

static unsigned single_cp(const struct iconv_table* t, unsigned b) {
  if (b >= 0x80)
    return t->high[b - 0x80] == 0xffff ? NO_CP : t->high[b - 0x80];
  if (t->flags & SJIS_ROMAN && (b == 0x5c || b == 0x7e))
    return b == 0x5c ? 0xa5 : 0x203e;
  return t->flags & NO_DEL && b == 0x7f ? NO_CP : b;
}

static unsigned pair_cp(const struct iconv_table* t, unsigned lead, unsigned trail) {
  unsigned u = row_lookup(t->two, t->ntwo, lead, trail);

  if (u == 0xfffe) {
    int i = find_pair(t->astral, t->nastral, lead << 8 | trail);

    return i < 0 ? NO_CP : 0x20000u + t->astral[i].b;
  }
  return u == 0xffff ? NO_CP : u;
}

static unsigned run_cp(const struct iconv_table* t, unsigned linear) {
  for (unsigned i = 0; i < t->nruns; i++)
    if (linear >= t->runs[i].linear && linear - t->runs[i].linear < t->runs[i].count)
      return t->runs[i].cp + (linear - t->runs[i].linear);
  return NO_CP;
}

/* The framing of the code sets, as that of the citrus modules of FreeBSD. */
static int dec_table(int id, const unsigned char* p, size_t n, unsigned* cp, size_t* used) {
  const struct iconv_table* t = &iconv_tables[id];
  unsigned b = p[0], u;

  *used = 1;
  switch (id) {
    case T_EUC_JP:
    case T_EUC_CN:
    case T_EUC_KR:
      if (b < 0x80)
        break;
      if (b == 0x8f && id == T_EUC_JP) {
        if (n < 3)
          return SHORT;
        u = row_lookup(t->three, t->nthree, p[1] | 0x80, p[2] | 0x80);
        *used = 3;
        *cp = u;
        return u == 0xffff ? UNMAPPED : OK;
      }
      if (n < 2)
        return SHORT;
      *used = 2;
      if (b == 0x8e)
        u = id == T_EUC_JP ? pair_cp(t, b, p[1] | 0x80) : NO_CP;
      else
        u = pair_cp(t, b | 0x80, p[1] | 0x80); /* the high bit of the trail byte does not matter */
      *cp = u;
      return u == NO_CP ? UNMAPPED : OK;
    case T_SHIFT_JIS:
    case T_CP932:
      if (!((b >= 0x81 && b <= 0x9f) || (b >= 0xe0 && b <= 0xfc)))
        break;
      if (n < 2)
        return SHORT;
      if (p[1] < 0x40 || p[1] == 0x7f || p[1] > 0xfc)
        return BAD;
      goto two;
    case T_GBK:
    case T_CP949:
    case T_GB18030:
      if (b <= 0x80)
        break;
      if (b == 0xff)
        return BAD;
      if (n < 2)
        return SHORT;
      if (id == T_GB18030 && p[1] >= 0x30 && p[1] <= 0x39) {
        if (n < 3)
          return SHORT;
        if (p[2] < 0x81 || p[2] > 0xfe)
          return BAD;
        if (n < 4)
          return SHORT;
        if (p[3] < 0x30 || p[3] > 0x39)
          return BAD;
        u = run_cp(t, (((b - 0x81) * 10 + (p[1] - 0x30)) * 126 + (p[2] - 0x81)) * 10 + (p[3] - 0x30));
        *used = 4;
        *cp = u;
        return u == NO_CP ? UNMAPPED : OK;
      }
      if (p[1] < 0x40 || p[1] == 0x7f || p[1] == 0xff)
        return BAD;
      goto two;
    case T_BIG5:
    case T_BIG5_HKSCS:
    case T_CP950:
      if (b < (id == T_CP950 ? 0xa1u : 0x81u) || b > 0xfe)
        break;
      if (n < 2)
        return SHORT;
      if (p[1] < 0x40 || (p[1] > 0x7e && p[1] < 0xa1) || p[1] == 0xff)
        return BAD;
      if (id == T_BIG5 && ((b == 0xa3 && p[1] >= 0xc0) || (b == 0xc8 && p[1] >= 0xd4)))
        return BAD;
      goto two;
  }
  u = single_cp(t, b);
  *cp = u;
  return u == NO_CP ? UNMAPPED : OK;
two:
  u = pair_cp(t, b, p[1]);
  *used = 2;
  *cp = u;
  return u == NO_CP ? UNMAPPED : OK;
}

/* The inverse of the decoding of a table: the code of each character of the BMP, 0 for none. Built at the first
   use and kept. Where several codes have a character, the smallest wins. */
struct reverse {
  uint32_t* page[256];
};
static struct reverse* reverse_tables[COUNT_OF(iconv_tables)];

static int reverse_add(struct reverse* r, unsigned cp, uint32_t code) {
  uint32_t** page;

  if (cp > 0xffff || !cp)
    return 1;
  page = &r->page[cp >> 8];
  if (!*page && !(*page = calloc(256, sizeof **page)))
    return 0;
  if (!(*page)[cp & 0xff])
    (*page)[cp & 0xff] = code;
  return 1;
}

static void reverse_free(struct reverse* r) {
  for (int i = 0; i < 256; i++)
    free(r->page[i]);
  free(r);
}

static int reverse_rows(struct reverse* r, const struct iconv_row* rows, unsigned n, uint32_t prefix) {
  for (unsigned i = 0; i < n; i++)
    for (unsigned k = 0; k < rows[i].count; k++) {
      unsigned u = iconv_pool[rows[i].offset + k];

      if (u < 0xfffe && !reverse_add(r, u, prefix | rows[i].lead << 8 | (rows[i].first + k)))
        return 0;
    }
  return 1;
}

static const struct reverse* reverse_of(int id) {
  const struct iconv_table* t = &iconv_tables[id];
  struct reverse* r = __atomic_load_n(&reverse_tables[id], __ATOMIC_ACQUIRE);
  struct reverse* expected = NULL;
  int ok = 1;

  if (r)
    return r;
  r = calloc(1, sizeof *r);
  if (!r)
    return NULL;
  for (unsigned b = 0; b < 256 && ok; b++) {
    unsigned u = single_cp(t, b);

    /* A lead byte has no single character; its entry in high is 0xFFFF. */
    if (u != NO_CP)
      ok = reverse_add(r, u, b);
  }
  ok = ok && reverse_rows(r, t->two, t->ntwo, 0) && reverse_rows(r, t->three, t->nthree, 0x8f0000);
  if (!ok) {
    reverse_free(r);
    return NULL;
  }
  if (!__atomic_compare_exchange_n(&reverse_tables[id], &expected, r, 0, __ATOMIC_RELEASE, __ATOMIC_ACQUIRE)) {
    reverse_free(r); /* another thread built it */
    return expected;
  }
  return r;
}

static uint32_t reverse_code(const struct reverse* r, unsigned cp) {
  return cp <= 0xffff && r->page[cp >> 8] ? r->page[cp >> 8][cp & 0xff] : 0;
}

/* The first replacement of cp in iconv_repl, or -1. */
static int find_repl(unsigned cp) {
  unsigned lo = 0, hi = COUNT_OF(iconv_repl);

  while (lo < hi) {
    unsigned m = (lo + hi) / 2;

    if (iconv_repl[m].cp < cp)
      lo = m + 1;
    else
      hi = m;
  }
  return lo < COUNT_OF(iconv_repl) && iconv_repl[lo].cp == cp ? (int)lo : -1;
}

static const uint16_t* ascii_replacement(unsigned cp) {
  for (int i = find_repl(cp); i >= 0 && i < (int)COUNT_OF(iconv_repl) && iconv_repl[i].cp == cp; i++) {
    const uint16_t* s = &iconv_repl_chars[iconv_repl[i].offset];
    const uint16_t* q = s;

    while (*q && *q < 0x80)
      q++;
    if (!*q)
      return s;
  }
  return NULL;
}

/* The bytes of a code, most significant first; their number. */
static size_t put_code(uint32_t code, unsigned char* o) {
  size_t n = code > 0xffffff ? 4 : code > 0xffff ? 3 : code > 0xff ? 2 : 1;

  for (size_t i = 0; i < n; i++)
    o[i] = (unsigned char)(code >> 8 * (n - 1 - i));
  return n;
}

static int question_counts(int id) {
  return iconv_tables[id].rule == RULE_QUESTION || id == T_GB18030;
}

/* The bytes of cp in o, 0 if the code set lacks it. */
static size_t enc_table(int id, unsigned cp, unsigned char* o) {
  const struct iconv_table* t = &iconv_tables[id];
  const struct reverse* r;
  uint32_t code;
  int i;

  if (!cp) {
    o[0] = 0;
    return 1;
  }
  if (cp <= 0xffff) {
    unsigned lo = 0, hi = t->nnone;

    while (lo < hi) {
      unsigned m = (lo + hi) / 2;

      if (t->none[m] < cp)
        lo = m + 1;
      else
        hi = m;
    }
    if (lo < t->nnone && t->none[lo] == cp)
      return 0;
    i = find_pair(t->pairs, t->npairs, cp);
    if (i >= 0)
      return put_code(t->pairs[i].b, o);
  }
  for (unsigned k = 0; k < t->nwide; k++)
    if (t->wide[k].a == cp)
      return put_code(t->wide[k].b, o);
  r = reverse_of(id);
  if (!r)
    return 0;
  code = reverse_code(r, cp);
  if (code)
    return put_code(code, o);
  if (cp > 0xffff) {
    for (unsigned k = 0; k < t->nastral; k++)
      if (cp == 0x20000u + t->astral[k].b)
        return put_code(t->astral[k].a, o);
    return 0;
  }
  for (unsigned k = 0; k < t->nruns; k++)
    if (cp >= t->runs[k].cp && cp - t->runs[k].cp < t->runs[k].count) {
      unsigned v = t->runs[k].linear + (cp - t->runs[k].cp);

      o[3] = 0x30 + v % 10;
      v /= 10;
      o[2] = 0x81 + v % 126;
      v /= 126;
      o[1] = 0x30 + v % 10;
      o[0] = 0x81 + v / 10;
      return 4;
    }
  if (t->rule == RULE_NONE)
    return 0;
  for (i = find_repl(cp); i >= 0 && i < (int)COUNT_OF(iconv_repl) && iconv_repl[i].cp == cp; i++) {
    const uint16_t* s = &iconv_repl_chars[iconv_repl[i].offset];
    size_t n = 0;

    if (t->rule == RULE_QUESTION) {
      code = s[1] ? 0 : reverse_code(r, s[0]);
      if (code)
        return put_code(code, o);
      o[0] = '?';
      return 1;
    }
    while (*s && (code = reverse_code(r, *s)) != 0 && code <= 0xff) {
      o[n++] = (unsigned char)code;
      s++;
    }
    if (!*s)
      return n;
  }
  return 0;
}

/* The shift state of ISO-2022 and UTF-7; all zero is the initial one. */
struct shift {
  uint8_t g0, g1, gl;       /* ISO-2022: the designated sets and the invoked one */
  uint8_t base64, bits;     /* UTF-7: inside a base64 run, and the bits of it not yet used */
  uint32_t cache;           /* UTF-7: those bits */
};

/* The sets of ISO-2022. G0 starts as ASCII, G1 as nothing, which decodes as ASCII. */
enum { SET_ASCII, SET_ROMAN, SET_JIS78, SET_JIS83, SET_KSC, SET_OTHER };

static unsigned jis_cp(int set, unsigned a, unsigned b) {
  if (set == SET_KSC)
    return pair_cp(&iconv_tables[T_EUC_KR], a | 0x80, b | 0x80);
  if (set == SET_JIS78) {
    int i = find_pair(iconv_jis78, COUNT_OF(iconv_jis78), a << 8 | b);

    if (i >= 0)
      return iconv_jis78[i].b ? iconv_jis78[i].b : NO_CP;
  }
  return pair_cp(&iconv_tables[T_EUC_JP], a | 0x80, b | 0x80);
}

/* A designation at p: its length, 0 if p does not start one, or -1 if the input ends inside one. */
static int designation(struct shift* s, const unsigned char* p, size_t n) {
  size_t i = 1;
  int multi = 0, g = 0, set = SET_OTHER;
  unsigned final;

  if (i >= n)
    return -1;
  if (p[i] == '$') {
    multi = 1;
    if (++i >= n)
      return -1;
  }
  if (strchr("()*+,-./", p[i]) && p[i]) {
    g = p[i] == ')' || p[i] == '-' ? 1 : p[i] == '(' || p[i] == ',' ? 0 : 2;
    if (++i >= n)
      return -1;
  } else if (!multi || !(p[i] == '@' || p[i] == 'A' || p[i] == 'B'))
    return 0;
  final = p[i];
  if (final < 0x30 || final > 0x7e)
    return 0;
  if (multi)
    set = final == '@' ? SET_JIS78 : final == 'B' ? SET_JIS83 : final == 'C' ? SET_KSC : SET_OTHER;
  else
    set = final == 'B' ? SET_ASCII : final == 'J' ? SET_ROMAN : SET_OTHER;
  if (g == 0)
    s->g0 = set;
  else if (g == 1)
    s->g1 = set;
  return (int)i + 1;
}

static int dec_iso2022(struct shift* s, int korean, const unsigned char* p, size_t n, unsigned* cp, size_t* used) {
  size_t i = 0;
  unsigned c, set;

  for (;;) {
    if (i == n) { /* shift sequences only */
      *used = i;
      return SKIP;
    }
    if (p[i] == 0x0e || p[i] == 0x0f) {
      s->gl = p[i++] == 0x0e;
      continue;
    }
    if (p[i] == 0x1b) {
      int k = designation(s, p + i, n - i);

      if (k > 0) {
        i += k;
        continue;
      }
      if (k < 0) {
        *used = i;
        return SHORT;
      }
    }
    break;
  }
  c = p[i];
  *used = 1; /* what //IGNORE skips */
  if (c >= 0x80)
    return BAD;
  set = s->gl ? s->g1 : s->g0;
  if (set == SET_ASCII || set == SET_ROMAN || c <= 0x20 || c == 0x7f) {
    *used = i + 1;
    *cp = set == SET_ROMAN && c == 0x5c ? 0xa5 : set == SET_ROMAN && c == 0x7e ? 0x203e : c;
    return OK;
  }
  if (set == SET_OTHER || (set == SET_KSC) != korean)
    return BAD;
  if (i + 1 >= n)
    return SHORT;
  if (p[i + 1] >= 0x80)
    return BAD;
  if (p[i + 1] <= 0x20 || p[i + 1] == 0x7f) {
    *used = i + 1;
    *cp = c;
    return OK;
  }
  *used = i + 2;
  *cp = jis_cp(set, c, p[i + 1]);
  return *cp == NO_CP ? UNMAPPED : OK;
}

static size_t enc_iso2022(struct shift* s, int korean, unsigned cp, unsigned char* o) {
  unsigned char code[4];
  unsigned jis = 0;
  int set = SET_ASCII;
  size_t n = 0;

  if (cp < 0x80) {
  } else if (korean) {
    if (enc_table(T_EUC_KR, cp, code) != 2 || code[0] < 0xa1)
      return 0;
    set = SET_KSC;
    jis = (code[0] & 0x7f) << 8 | (code[1] & 0x7f);
  } else if (cp == 0xa5 || cp == 0x203e) {
    set = SET_ROMAN;
    cp = cp == 0xa5 ? 0x5c : 0x7e;
  } else if (enc_table(T_EUC_JP, cp, code) == 2 && code[0] >= 0xa1) {
    set = SET_JIS83;
    jis = (code[0] & 0x7f) << 8 | (code[1] & 0x7f);
  } else {
    int i = find_pair(iconv_jis78_encode, COUNT_OF(iconv_jis78_encode), cp);

    if (cp > 0xffff || i < 0)
      return 0;
    set = SET_JIS78;
    jis = iconv_jis78_encode[i].b;
  }

  if (set == SET_KSC) {
    /* RFC 1557: KS X 1001 is designated to G1 and invoked with SO. */
    if (s->g1 != SET_KSC) {
      memcpy(o + n, "\033$)C", 4);
      n += 4;
      s->g1 = SET_KSC;
    }
    if (!s->gl)
      o[n++] = 0x0e;
    s->gl = 1;
  } else {
    if (s->gl)
      o[n++] = 0x0f;
    s->gl = 0;
    if (s->g0 != set) {
      o[n++] = 0x1b;
      if (set == SET_JIS83 || set == SET_JIS78)
        o[n++] = '$';
      else
        o[n++] = '(';
      o[n++] = set == SET_ASCII || set == SET_JIS83 ? 'B' : set == SET_ROMAN ? 'J' : '@';
      s->g0 = set;
    }
  }
  if (set == SET_ASCII || set == SET_ROMAN)
    o[n++] = (unsigned char)cp;
  else {
    o[n++] = jis >> 8;
    o[n++] = jis & 0xff;
  }
  return n;
}

static size_t end_iso2022(struct shift* s, int korean, unsigned char* o) {
  size_t n = 0;

  if (s->gl)
    o[n++] = 0x0f;
  if (!korean && s->g0 != SET_ASCII) {
    memcpy(o + n, "\033(B", 3);
    n += 3;
  }
  s->g0 = SET_ASCII;
  s->gl = 0;
  return n;
}

static const char base64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

/* The characters of UTF-7 that stand for themselves (RFC 2152): the set D and white space. The decoder also
   takes the set O. */
static int utf7_direct(unsigned c, int optional) {
  if (!c || c >= 0x80)
    return 0;
  if ((c | 0x20) >= 'a' && (c | 0x20) <= 'z')
    return 1;
  return (c >= '0' && c <= '9') || strchr("'(),-./:? \t\r\n", c) || (optional && strchr("!\"#$%&*;<=>@[]^_`{|}", c));
}

/* One UTF-16 unit from p[*i]: OK, SHORT, BAD or EINVAL's SHORT for a run that ends in the middle. */
static int utf7_unit(struct shift* s, const unsigned char* p, size_t n, size_t* i, unsigned* unit) {
  for (;;) {
    unsigned c;
    const char* q;

    if (*i == n)
      return SKIP;
    c = p[(*i)++];
    if (c >= 0x80)
      return BAD;
    if (!s->base64) {
      if (c == '+') {
        s->base64 = 1;
        s->cache = 0;
        s->bits = 0;
        continue;
      }
      if (!utf7_direct(c, 1))
        return BAD;
      *unit = c;
      return OK;
    }
    if (c == '-' && !s->cache) {
      s->base64 = 0;
      *unit = '+';
      return OK;
    }
    q = c ? strchr(base64, c) : NULL;
    if (!q) {
      if (s->bits >= 6)
        return SHORT;
      s->base64 = 0;
      s->bits = 0;
      s->cache = 0;
      if (c == '-')
        continue;
      if (!utf7_direct(c, 1) && c != '+')
        return BAD;
      *unit = c;
      return OK;
    }
    s->cache = (s->cache << 6 | (uint32_t)(q - base64)) & 0x3fffff;
    if (s->bits < 10)
      s->bits += 6;
    else {
      s->bits -= 10;
      *unit = s->cache >> s->bits & 0xffff;
      return *unit ? OK : BAD;
    }
  }
}

static int dec_utf7(struct shift* s, const unsigned char* p, size_t n, unsigned* cp, size_t* used) {
  size_t i = 0;
  unsigned u, v;
  int r = utf7_unit(s, p, n, &i, &u);

  if (r == OK && u >= 0xd800 && u <= 0xdbff) {
    r = utf7_unit(s, p, n, &i, &v);
    if (r == SKIP)
      r = SHORT;
    if (r == OK) {
      if (v < 0xdc00 || v > 0xdfff)
        r = BAD;
      else
        u = 0x10000 + ((u - 0xd800) << 10) + (v - 0xdc00);
    }
  }
  *used = r == BAD ? 1 : i;
  if (r == OK)
    *cp = u;
  /* The input ends after '+' or inside a run that has not completed a unit. */
  else if (r == SKIP && s->base64 && s->bits)
    return SHORT;
  return r;
}

static size_t utf7_put(struct shift* s, unsigned u, unsigned char* o) {
  size_t n = 0;

  if (u == '+' || utf7_direct(u, 0)) {
    if (s->base64) {
      if (s->bits)
        o[n++] = base64[s->cache << (6 - s->bits) & 0x3f];
      s->bits = 0;
      s->cache = 0;
      s->base64 = 0;
      if (u == '-' || (u && strchr(base64, u)))
        o[n++] = '-';
    }
    o[n++] = (unsigned char)u;
    if (u == '+')
      o[n++] = '-';
  } else {
    int bits = 16 + s->bits;

    if (!s->base64) {
      o[n++] = '+';
      s->base64 = 1;
    }
    s->cache = s->cache << 16 | u;
    s->bits = bits % 6;
    while ((bits -= 6) >= 0)
      o[n++] = base64[s->cache >> bits & 0x3f];
  }
  return n;
}

static size_t enc_utf7(struct shift* s, unsigned cp, unsigned char* o) {
  if (cp > 0x10ffff)
    return 0;
  if (cp < 0x10000)
    return utf7_put(s, cp, o);
  cp -= 0x10000;
  size_t n = utf7_put(s, 0xd800 + (cp >> 10), o);
  return n + utf7_put(s, 0xdc00 + (cp & 0x3ff), o + n);
}

static size_t end_utf7(struct shift* s, unsigned char* o) {
  size_t n = 0;

  if (s->base64 && s->bits) {
    o[n++] = base64[s->cache << (6 - s->bits) & 0x3f];
    o[n++] = '-';
  }
  s->base64 = 0;
  s->bits = 0;
  s->cache = 0;
  return n;
}
