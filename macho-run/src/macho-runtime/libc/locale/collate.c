/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* strcoll, strxfrm and the wide versions for the locales that do not collate by value (wchar-string.c calls here
   through mrun_locale_ops). The order is that of macOS 26: the Unicode Collation Algorithm with the DUCET and the
   tailorings of CLDR, limited to the characters that macOS sorts in a locale (collation-data.h). The levels:
     1 to 3  primary, secondary and tertiary weights of the collation elements
     4       the code points of those characters, the ones without any weight first
     5       the code points of the other characters, which the levels before skip
   macOS returns the difference of two weights; here the result is -1, 0 or 1. Its strxfrm loses the third level
   (strxfrm("a") and strxfrm("A") are equal there), this one keeps the order of strcoll. */
#include <stddef.h>
#include <string.h>
#include "collation-data.h"
#include "mrun-locale.h"

extern size_t strnlen(const char*, size_t); /* the iPhoneOS 4.2 SDK does not declare it */

typedef int wchar;
typedef __typeof__(sizeof 0) usize;
typedef struct {
  char bytes[128];
} mbstate_t_;
usize mbrtowc_l(wchar*, const char*, usize, mbstate_t_*, void*);

#define LEVELS 5
#define BAD_BYTE 0x110000 /* plus the byte: not a character of LC_CTYPE */
#define BLOCK 32          /* characters remembered while going backwards */

struct coll {
  const struct coll_table* t;
  const unsigned short* sb; /* the code points of the bytes above 127 of a single-byte code set */
  const void* loc;
  int wide;
};

struct iter {
  const struct coll* c;
  const char* s;
  const wchar* w;
  int level;
  const unsigned* ce; /* the collation elements still to do */
  int nce;
  unsigned cp[3], flag; /* the code points of the element for level 4, and whether it has a weight */
  int ncp, icp;
  /* for the accents from the end: the first of the two below is the string, `left` the number of its characters
     before those in `pos` */
  const char* s0;
  const wchar* w0;
  usize left;
  int npos;
  struct {
    const char* s;
    const wchar* w;
  } pos[BLOCK];
};

/* The table of a locale name ("de_DE.ISO8859-1"): first an entry for this name, then one for the language and code
   set in any country. UTF-8 and names without a code set share their entries. */
static const struct coll_table* table_of_name(const char* name) {
  char key[2][32];
  usize n = 0;

  for (const char* p = name; *p && n < sizeof key[0] - 1; p++) {
    if (!strncmp(p, ".UTF-8", 6))
      p += 5;
    else
      key[0][n++] = *p;
  }
  key[0][n] = 0;
  key[1][0] = 0;
  if (n >= 5 && key[0][2] == '_') {
    memcpy(key[1], key[0], 2);
    strcpy(key[1] + 2, key[0] + 5);
  }
  for (int k = 0; k < 2; k++)
    for (usize i = 0; i < sizeof coll_names / sizeof coll_names[0]; i++)
      if (!strcmp(coll_names[i].name, key[k]))
        return &coll_tables[coll_names[i].table];
  return 0;
}

static int open_coll(struct coll* c, const void* loc, int wide) {
  static unsigned cache; /* the last locale and its table: (locale + 1) << 8 | (table + 1) */
  const char* name;
  int d = mrun_collate_locale(loc, &name, &c->sb);
  unsigned last = __atomic_load_n(&cache, __ATOMIC_RELAXED);

  if (d < 0)
    return 0;
  if (last >> 8 != (unsigned)d + 1) {
    const struct coll_table* t = table_of_name(name);

    last = (unsigned)(d + 1) << 8 | (t ? (unsigned)(t - coll_tables) + 1 : 0);
    __atomic_store_n(&cache, last, __ATOMIC_RELAXED);
  }
  if (!(last & 255))
    return 0;
  c->t = &coll_tables[(last & 255) - 1];
  c->loc = loc;
  c->wide = wide;
  return 1;
}

/* The next character of a string (of the iterator's string, at its position *pos); 0 at the end. */
static unsigned next_char(const struct coll* c, const char** s, const wchar** w) {
  unsigned char b;
  mbstate_t_ st;
  wchar wc;
  usize n;

  if (c->wide)
    return **w ? (unsigned)*(*w)++ : 0;
  b = **s;
  if (b < 0x80) {
    *s += b != 0;
    return b;
  }
  memset(&st, 0, sizeof st);
  n = mbrtowc_l(&wc, *s, strnlen(*s, 4), &st, (void*)c->loc);
  if (n == 0 || n > 4) {
    ++*s;
    return BAD_BYTE + b;
  }
  *s += n;
  return (unsigned)wc;
}

/* The code point of a character; 0 if the locale does not sort it. */
static unsigned code_point(const struct coll* c, unsigned ch) {
  const struct coll_table* t = c->t;
  int lo = 0, hi = t->nranges;

  if (c->sb && ch >= 128 && ch < 256)
    ch = c->sb[ch - 128] == 0xffff ? BAD_BYTE : c->sb[ch - 128];
  while (lo < hi) {
    int mid = (lo + hi) / 2;

    if (ch < coll_range[t->range + mid][0])
      hi = mid;
    else if (ch > coll_range[t->range + mid][1])
      lo = mid + 1;
    else
      return ch;
  }
  return 0;
}

static int find_cp(const unsigned short* a, int n, unsigned cp) {
  int lo = 0, hi = n;

  while (lo < hi) {
    int mid = (lo + hi) / 2;

    if (a[mid] == cp)
      return mid;
    if (a[mid] < cp)
      lo = mid + 1;
    else
      hi = mid;
  }
  return -1;
}

/* The collation elements of the next character or contraction. */
static void element(struct iter* it, unsigned cp) {
  const struct coll_table* t = it->c->t;
  const struct coll_contr* k = coll_contr + t->contr;
  unsigned val = 0;
  int lo = 0, hi = t->ncontr, len = 1, i;

  it->cp[0] = cp;
  /* the contractions are sorted: the first one that starts with cp */
  while (lo < hi) {
    int mid = (lo + hi) / 2;

    if (k[mid].c[0] < cp)
      lo = mid + 1;
    else
      hi = mid;
  }
  for (; lo < t->ncontr && k[lo].c[0] == cp; lo++) {
    const char* s = it->s;
    const wchar* w = it->w;
    int n = k[lo].c[2] ? 3 : 2;

    if (n <= len)
      continue;
    for (i = 1; i < n && code_point(it->c, next_char(it->c, &s, &w)) == k[lo].c[i]; i++)
      ;
    if (i == n) {
      len = n;
      val = k[lo].val;
    }
  }
  for (i = 1; i < len; i++)
    it->cp[i] = code_point(it->c, next_char(it->c, &it->s, &it->w));
  if (len == 1) {
    if ((i = find_cp(coll_ovr_cp + t->ovr, t->novr, cp)) >= 0)
      val = coll_ovr_val[t->ovr + i];
    else
      val = coll_val[find_cp(coll_cp, sizeof coll_cp / sizeof coll_cp[0], cp)];
  }
  it->ce = coll_ces + (val >> 8);
  it->nce = val & 255;
  it->flag = 0;
  for (i = 0; i < it->nce; i++)
    if (it->ce[i])
      it->flag = 1;
  it->ncp = len;
  it->icp = 0;
}

/* The character before the last one returned, for the accents of French in Canada (the order of the characters is
   reversed, the weights of one character are not). There are no contractions there. A block of positions is found
   with a walk from the start. */
static unsigned previous_char(struct iter* it) {
  const char* s;
  const wchar* w;

  if (!it->npos) {
    usize skip;

    if (!it->left)
      return 0;
    skip = it->left > BLOCK ? it->left - BLOCK : 0;
    s = it->s0;
    w = it->w0;
    for (usize i = 0; i < skip; i++)
      next_char(it->c, &s, &w);
    for (; it->npos < (int)(it->left - skip); it->npos++) {
      it->pos[it->npos].s = s;
      it->pos[it->npos].w = w;
      next_char(it->c, &s, &w);
    }
    it->left = skip;
  }
  s = it->pos[--it->npos].s;
  w = it->pos[it->npos].w;
  return next_char(it->c, &s, &w);
}

/* The next weight of the iterator's level; 0 at the end of the string. */
static unsigned next_weight(struct iter* it) {
  for (;;) {
    unsigned ch, cp;

    if (it->level < 3) {
      while (it->nce) {
        unsigned ce = *it->ce++;
        unsigned w = it->level == 0 ? ce >> 16 : it->level == 1 ? ce >> 7 & 0x1ff : ce & 0x7f;

        it->nce--;
        if (w)
          return w;
      }
    } else if (it->level == 3 && it->icp < it->ncp) {
      return it->flag << 21 | it->cp[it->icp++];
    }
    ch = it->level == 1 && it->c->t->backwards ? previous_char(it) : next_char(it->c, &it->s, &it->w);
    if (!ch)
      return 0;
    cp = code_point(it->c, ch);
    if (it->level == 4) {
      if (!cp)
        return ch;
    } else if (cp) {
      element(it, cp);
    }
  }
}

static void start(struct iter* it, const struct coll* c, const void* s, int level) {
  memset(it, 0, sizeof *it);
  it->c = c;
  it->s = s;
  it->w = s;
  it->level = level;
  if (level == 1 && c->t->backwards) {
    const char* p = s;
    const wchar* w = s;

    it->s0 = p;
    it->w0 = w;
    while (next_char(c, &p, &w))
      it->left++;
  }
}

int mrun_collate(const void* loc, const void* a, const void* b, int wide, int* result) {
  struct coll c;
  struct iter x, y;

  if (!open_coll(&c, loc, wide))
    return 0;
  *result = 0;
  for (int level = 0; level < LEVELS && !*result; level++) {
    unsigned v, w;

    start(&x, &c, a, level);
    start(&y, &c, b, level);
    do {
      v = next_weight(&x);
      w = next_weight(&y);
    } while (v == w && v);
    if (v != w)
      *result = v < w ? -1 : 1;
  }
  return 1;
}

/* The result of strxfrm: the weights of the levels one after the other, with a separator below every weight. A
   weight is one wide character, or a fixed number of bytes of six bits each, from '0' on. */
struct out {
  char* d;
  wchar* wd;
  usize n, len;
};

static void put(struct out* o, unsigned v) {
  if (o->len + 1 < o->n) {
    if (o->wd)
      o->wd[o->len] = v;
    else
      o->d[o->len] = v;
  }
  o->len++;
}

int mrun_transform(const void* loc, const void* s, int wide, void* dst, usize n, usize* len) {
  struct coll c;
  struct iter it;
  struct out o = {wide ? 0 : dst, wide ? dst : 0, n, 0};

  if (!open_coll(&c, loc, wide))
    return 0;
  for (int level = 0; level < LEVELS; level++) {
    unsigned v;

    if (level)
      put(&o, wide ? 1 : '.');
    start(&it, &c, s, level);
    while ((v = next_weight(&it))) {
      if (wide) {
        put(&o, v + 1);
        continue;
      }
      for (int shift = level < 3 ? 12 : 18; shift >= 0; shift -= 6)
        put(&o, '0' + (v >> shift & 63));
    }
  }
  if (n) {
    usize end = o.len < n - 1 ? o.len : n - 1;

    if (wide)
      o.wd[end] = 0;
    else
      o.d[end] = 0;
  }
  *len = o.len;
  return 1;
}
