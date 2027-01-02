/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* Locales: setlocale, the POSIX 2008 locale objects, localeconv, nl_langinfo and the Unicode data of the UTF-8
   locales. The names are those of /usr/share/locale of macOS ("en_US.UTF-8", "de_DE", "fr_FR.ISO8859-15",
   ...) and "C", "POSIX" and "C.UTF-8". A name is valid for a category if macOS has that category's file for
   it: locale-data.h (tools/gen-locale-data.py) holds the numeric, monetary, time and message data of
   every name, from the locale sources of FreeBSD and CLDR. "UTF-8" has LC_CTYPE only. The characters follow the code set of the name: UTF-8 (also a name
   without a code set), US-ASCII, the single-byte ISO8859-x, KOI8 and CP125x sets, and bytes as characters for
   the C locale. The multibyte Asian code sets (SJIS, eucJP, GB2312, Big5, ...) have multibyte characters
   (multibyte.c) with the classes and case mapping of cjk-data.h (tools/gen-cjk-data.py), from Unicode data
   (SJIS) and the mklocale sources of FreeBSD. */
#include <mrun-fork.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include "mrun-locale.h"

extern int __mb_cur_max;
extern int mrun_private_key_create(unsigned long*, void (*)(void*)); /* pthread-stubs.c */
extern int pthread_setspecific(unsigned long, const void*);
extern void* pthread_getspecific(unsigned long);

#define NCAT 6
/* The index of a category in struct xloc is its LC_* value minus 1: collate, ctype, monetary, numeric, time,
   messages. */
#define CAT_COLLATE 0
#define CAT_CTYPE 1
#define CAT_MONETARY 2
#define CAT_NUMERIC 3
#define CAT_TIME 4
#define CAT_MESSAGES 5
#define NAMELEN 40
#define GLOBAL_LOCALE ((void*)-1)

/* struct lconv of Darwin: ten strings, then fourteen char fields. */
struct lconv {
  char *decimal_point, *thousands_sep, *grouping, *int_curr_symbol, *currency_symbol, *mon_decimal_point,
      *mon_thousands_sep, *mon_grouping, *positive_sign, *negative_sign;
  char int_frac_digits, frac_digits, p_cs_precedes, p_sep_by_space, n_cs_precedes, n_sep_by_space,
      p_sign_posn, n_sign_posn, int_p_cs_precedes, int_n_cs_precedes, int_p_sep_by_space,
      int_n_sep_by_space, int_p_sign_posn, int_n_sign_posn;
};

/* A locale: the name of every category as given, and the entry of ldefs that it means (-1: C or POSIX). */
struct xloc {
  char name[NCAT][NAMELEN];
  short def[NCAT];
  /* The results of localeconv_l and nl_langinfo_l(CRNCYSTR): as on Darwin, every locale has its own. */
  struct lconv conv;
  char crncy[64];
};

static struct xloc c_locale = {{"C", "C", "C", "C", "C", "C"}, {-1, -1, -1, -1, -1, -1}};
static struct xloc global_locale = {{"C", "C", "C", "C", "C", "C"}, {-1, -1, -1, -1, -1, -1}};
static volatile int state_lock;
MRUN_FORK_LOCK(state_lock, MRUN_RANK_OUTER);
static unsigned long thread_key;
static volatile int thread_key_made;

/* The category index of each bit of a locale mask (LC_COLLATE_MASK is bit 0, then ctype, messages, monetary,
   numeric, time). */
static const unsigned char mask_cat[NCAT] = {0, 1, 5, 2, 3, 4};
static const char* const env_name[NCAT] = {"LC_COLLATE", "LC_CTYPE", "LC_MONETARY",
                                           "LC_NUMERIC", "LC_TIME",  "LC_MESSAGES"};

/* ---- Unicode data ---- */

struct ucd_case {
  unsigned first;
  unsigned short count;
  unsigned char step;
  int delta;
};
#include "unicode-data.h"
#include "locale-data.h"
#include "cjk-data.h"

static unsigned ucd_flags(int c) {
  unsigned lo = 0, hi = UCD_NRUN;

  if (c < 128 || c > 0x10ffff)
    return 0;
  while (hi - lo > 1) {
    unsigned mid = (lo + hi) / 2;

    if (((unsigned)ucd_start[mid] | (unsigned)ucd_start_hi[mid] << 16) <= (unsigned)c)
      lo = mid;
    else
      hi = mid;
  }
  return ucd_pal[ucd_id[lo]];
}

static int ucd_map(const struct ucd_case* t, unsigned n, int c) {
  unsigned lo = 0, hi = n;

  if (c < 128)
    return c;
  while (lo < hi) {
    unsigned mid = (lo + hi) / 2;

    if (t[mid].first <= (unsigned)c)
      lo = mid + 1;
    else
      hi = mid;
  }
  if (lo) {
    const struct ucd_case* e = &t[lo - 1];
    unsigned d = (unsigned)c - e->first;

    if (d <= (unsigned)(e->count - 1) * e->step && d % e->step == 0)
      return c + e->delta;
  }
  return c;
}

static int ucd_upper(int c) {
  return ucd_map(ucd_up, UCD_NUP, c);
}

static int ucd_lower(int c) {
  return ucd_map(ucd_lo, UCD_NLO, c);
}


/* ---- locale objects ---- */

/* Acquire: a thread that sees the flag without the lock must see the key. */
static int has_thread_key(void) {
  return __atomic_load_n(&thread_key_made, __ATOMIC_ACQUIRE);
}

static const struct xloc* thread_locale(void) {
  const struct xloc* l = has_thread_key() ? pthread_getspecific(thread_key) : 0;

  return l ? l : &global_locale;
}

static const struct xloc* resolve(const void* l) {
  if (!l)
    return &c_locale;
  if (l == GLOBAL_LOCALE)
    return &global_locale;
  if (l == MRUN_CURRENT_LOCALE)
    return thread_locale();
  return l;
}

/* ---- locale data ---- */

#define CT_NONE 0
#define CT_UTF8 1
#define CT_ASCII 2
#define CT_SB 3
#define CT_EUC2 MRUN_CT_EUC2
#define CT_EUCJP MRUN_CT_EUCJP
#define CT_SJIS MRUN_CT_SJIS
#define CT_GBK MRUN_CT_GBK
#define CT_GB18030 MRUN_CT_GB18030
#define CT_BIG5 MRUN_CT_BIG5
#define SWM 0xe0000000u

static const char* str(unsigned id) {
  return lpool + lstr[id];
}

static int def_cmp(const char* name, int i) {
  return strcmp(name, str(ldefs[i].name));
}

/* The entry of ldefs for a name, or -1. */
static int find_def(const char* name) {
  int lo = 0, hi = LNDEFS;

  while (lo < hi) {
    int mid = (lo + hi) / 2, c = def_cmp(name, mid);

    if (!c)
      return mid;
    if (c < 0)
      hi = mid;
    else
      lo = mid + 1;
  }
  return -1;
}

/* How the characters of the LC_CTYPE category of a locale work: CT_* in the low byte, and for CT_SB the table
   of the code set in the next. */
static int ctype_of(const void* loc) {
  int d = resolve(loc)->def[CAT_CTYPE];
  const unsigned char* k;

  if (d < 0)
    return CT_NONE;
  k = lkind[ldefs[d].codeset];
  switch (k[0]) {
    case 1:
      return CT_UTF8;
    case 2:
      return CT_ASCII;
    case 3:
      return CT_SB | k[1] << 8;
    case 4: { // the multibyte code sets of Asia, by the name; Big5HKSCS is not supported (as on macOS, bytes)
      const char* cs = strchr(resolve(loc)->name[CAT_CTYPE], '.');

      if (!cs)
        return CT_NONE;
      cs++;
      if (!strcmp(cs, "eucJP"))
        return CT_EUCJP;
      if (!strcmp(cs, "eucCN") || !strcmp(cs, "GB2312") || !strcmp(cs, "eucKR") || !strcmp(cs, "CP949"))
        return CT_EUC2;
      if (!strcmp(cs, "SJIS"))
        return CT_SJIS;
      if (!strcmp(cs, "GBK"))
        return CT_GBK;
      if (!strcmp(cs, "GB18030"))
        return CT_GB18030;
      if (!strcmp(cs, "Big5"))
        return CT_BIG5;
    }
  }
  return CT_NONE;
}

static unsigned sb_flags(int kind, int c) {
  unsigned u;

  if (c < 128 || c > 255)
    return 0;
  u = lsb[kind >> 8][c - 128];
  return u == 0xffff ? 0 : ucd_flags((int)u) & ~SWM;
}

/* The upper or lower case of a byte of a single-byte code set: the byte of the mapped character. */
static int sb_map(int kind, int c, int upper) {
  const unsigned short* t = lsb[kind >> 8];
  unsigned u, m;

  if (c < 128 || c > 255 || (u = t[c - 128]) == 0xffff)
    return c;
  m = (unsigned)(upper ? ucd_upper((int)u) : ucd_lower((int)u));
  if (m < 128)
    return (int)m;
  for (int b = 0; b < 128; b++)
    if (t[b] == m)
      return 128 + b;
  return c;
}

/* The table of cjk-data.h of a multibyte code set of Asia: by the name, as eucCN and GB2312 are one. */
static const struct cjk_table* cjk_of(const void* loc, int kind) {
  const char* cs;

  if ((kind & 255) < CT_EUC2 || (kind & 255) > CT_BIG5 || !(cs = strchr(resolve(loc)->name[CAT_CTYPE], '.')))
    return 0;
  cs++;
  if ((kind & 255) == CT_EUC2)
    return &cjk_tables[!strcmp(cs, "eucCN") || !strcmp(cs, "GB2312") ? 4 : !strcmp(cs, "CP949") ? 7 : 6];
  return &cjk_tables[(kind & 255) == CT_EUCJP ? 0 : (kind & 255) == CT_SJIS ? 1 : (kind & 255) == CT_GBK ? 2
                     : (kind & 255) == CT_GB18030 ? 3 : 5];
}

static unsigned cjk_flags(const struct cjk_table* t, int c) {
  int lo = 0, hi = t->nruns;

  while (hi - lo > 1) {
    int mid = (lo + hi) / 2;

    if (t->runs[mid][0] <= (unsigned)c)
      lo = mid;
    else
      hi = mid;
  }
  return c >= 128 && t->runs[lo][0] <= (unsigned)c ? t->runs[lo][1] : 0;
}

static int cjk_map(const struct cjk_table* t, int c, int upper) {
  int lo = 0, hi = t->nmaps;

  while (lo < hi) {
    int mid = (lo + hi) / 2;

    if (t->maps[mid][0] < (unsigned)c)
      lo = mid + 1;
    else
      hi = mid;
  }
  return lo < t->nmaps && t->maps[lo][0] == (unsigned)c ? (int)t->maps[lo][upper ? 1 : 2] : c;
}

static unsigned flags_of(const void* loc, int c) {
  int kind = ctype_of(loc);
  const struct cjk_table* t = cjk_of(loc, kind);

  if (t)
    return cjk_flags(t, c);

  if (c > 0x10ffff)
    return 0;
  if ((kind & 255) == CT_UTF8)
    return ucd_flags(c);
  if ((kind & 255) == CT_SB)
    return sb_flags(kind, c);
  return 0;
}

static int upper_of(const void* loc, int c) {
  int kind = ctype_of(loc);
  const struct cjk_table* t = cjk_of(loc, kind);

  if (t)
    return cjk_map(t, c, 1);

  if (c > 0x10ffff)
    return c;
  if ((kind & 255) == CT_UTF8)
    return ucd_upper(c);
  return (kind & 255) == CT_SB ? sb_map(kind, c, 1) : c;
}

static int lower_of(const void* loc, int c) {
  int kind = ctype_of(loc);
  const struct cjk_table* t = cjk_of(loc, kind);

  if (t)
    return cjk_map(t, c, 0);

  if (c > 0x10ffff)
    return c;
  if ((kind & 255) == CT_UTF8)
    return ucd_lower(c);
  return (kind & 255) == CT_SB ? sb_map(kind, c, 0) : c;
}

static const char* radix_of(const void* loc) {
  const struct xloc* l = resolve(loc);
  int nd = l->def[CAT_NUMERIC];

  return nd >= 0 ? str(lnum[ldefs[nd].num].dp) : ".";
}

static const char* grouping_of(const void* loc, const char** separator) {
  const struct xloc* l = resolve(loc);
  int nd = l->def[CAT_NUMERIC];

  *separator = nd >= 0 ? str(lnum[ldefs[nd].num].ts) : "";
  return nd >= 0 ? str(lnum[ldefs[nd].num].grp) : "";
}

static const char* time_of(const void* loc, int i) {
  int d = resolve(loc)->def[CAT_TIME];

  return d >= 0 ? str(ltime[ldefs[d].time][i]) : 0;
}

static const struct mrun_locale_ops ops = {ctype_of, flags_of, upper_of, lower_of, mrun_collate, mrun_transform,
                                           radix_of, time_of, grouping_of};

/* The entry of ldefs that a name means for a category, -1 for C and POSIX, -2 if there is none. "C.UTF-8" has the
   characters of UTF-8 and the data of C. */
static int lookup_cat(int cat, const char* name) {
  int d;

  if (strlen(name) >= NAMELEN)
    return -2;
  if (!strcmp(name, "C") || !strcmp(name, "POSIX"))
    return -1;
  d = find_def(name);
  if (d < 0)
    return -2;
  if (ldefs[d].have >> cat & 1)
    return d;
  if (!strcmp(name, "C.UTF-8"))
    return -1;
  return -2;
}

/* The name that the environment gives a category: LC_ALL, the variable of the category, LANG. */
static const char* env_locale(int cat) {
  const char* v = getenv("LC_ALL");

  if (!v || !*v)
    v = getenv(env_name[cat]);
  if (!v || !*v)
    v = getenv("LANG");
  return v && *v ? v : "C";
}

static void install(void) {
  mrun_locale_ops = &ops;
}

static void set_cat(struct xloc* l, int cat, const char* name, int def) {
  strcpy(l->name[cat], name);
  l->def[cat] = (short)def;
}

/* The name and entry of a category for the argument of setlocale or newlocale; "" is the environment. */
static int lookup(int cat, const char* name, const char** out) {
  if (!*name)
    name = env_locale(cat);
  *out = name;
  return lookup_cat(cat, name);
}

static void update_mb_cur_max(void) {
  __mb_cur_max = mrun_mb_cur_max(ctype_of(&global_locale));
}

static const char* query_all(void) {
  static char all[NCAT * NAMELEN];
  int same = 1;

  for (int i = 1; i < NCAT; i++)
    same = same && !strcmp(global_locale.name[0], global_locale.name[i]);
  if (same)
    return global_locale.name[0];
  all[0] = 0;
  for (int i = 0; i < NCAT; i++) {
    if (i)
      strcat(all, "/");
    strcat(all, global_locale.name[i]);
  }
  return all;
}

char* setlocale(int category, const char* name) {
  const char* nm[NCAT];
  int def[NCAT], from, to;

  if (category < 0 || category > NCAT) {
    errno = EINVAL;
    return 0;
  }
  if (!name)
    return (char*)(category ? global_locale.name[category - 1] : query_all());
  from = category ? category - 1 : 0;
  to = category ? category : NCAT;
  if (!category && strchr(name, '/')) {
    /* "collate/ctype/monetary/numeric/time/messages", as the query returns it. */
    static char buf[NCAT * NAMELEN];
    char* p = buf;

    if (strlen(name) >= sizeof buf)
      return 0;
    strcpy(buf, name);
    for (int i = 0; i < NCAT; i++) {
      char* e = i < NCAT - 1 ? strchr(p, '/') : 0;

      if (i < NCAT - 1 && !e)
        return 0;
      if (e)
        *e = 0;
      nm[i] = p;
      def[i] = lookup_cat(i, p);
      if (def[i] == -2 || (i == NCAT - 1 && strchr(p, '/')))
        return 0;
      p = e + 1;
    }
  } else {
    for (int i = from; i < to; i++)
      if ((def[i] = lookup(i, name, &nm[i])) == -2) {
        errno = ENOENT;
        return 0;
      }
  }
  mrun_lock(&state_lock);
  for (int i = from; i < to; i++) {
    set_cat(&global_locale, i, nm[i], def[i]);
    if (def[i] >= 0)
      install();
  }
  update_mb_cur_max();
  mrun_unlock(&state_lock);
  return (char*)(category ? global_locale.name[category - 1] : query_all());
}

void* newlocale(int mask, const char* name, void* base) {
  struct xloc t;
  struct xloc* r;

  if (mask & ~0x3f || !name) {
    errno = EINVAL;
    return 0;
  }
  t = *resolve(base);
  for (int b = 0; b < NCAT; b++) {
    const char* nm;
    int d;

    if (!(mask >> b & 1))
      continue;
    if ((d = lookup(mask_cat[b], name, &nm)) == -2) {
      errno = ENOENT;
      return 0;
    }
    set_cat(&t, mask_cat[b], nm, d);
    if (d >= 0)
      install();
  }
  if (base && base != GLOBAL_LOCALE) {
    *(struct xloc*)base = t;
    return base;
  }
  r = malloc(sizeof *r);
  if (!r)
    return 0;
  *r = t;
  return r;
}

void* duplocale(void* l) {
  struct xloc* r = malloc(sizeof *r);

  if (!r)
    return 0;
  *r = *resolve(l);
  return r;
}

int freelocale(void* l) {
  if (l && l != GLOBAL_LOCALE)
    free(l);
  return 0;
}

void* uselocale(void* l) {
  void* prev = has_thread_key() ? pthread_getspecific(thread_key) : 0;

  if (!prev)
    prev = GLOBAL_LOCALE;
  if (!l)
    return prev;
  if (!has_thread_key()) {
    mrun_lock(&state_lock);
    if (!thread_key_made) {
      mrun_private_key_create(&thread_key, 0);
      __atomic_store_n(&thread_key_made, 1, __ATOMIC_RELEASE);
    }
    mrun_unlock(&state_lock);
  }
  install();
  pthread_setspecific(thread_key, l == GLOBAL_LOCALE ? 0 : l);
  return prev;
}

/* Darwin extension: the name of one category (one LC_*_MASK bit) of a locale. */
const char* querylocale(int mask, void* l) {
  for (int b = 0; b < NCAT; b++)
    if (mask == 1 << b)
      return resolve(l)->name[mask_cat[b]];
  errno = EINVAL;
  return 0;
}

int mrun_collate_locale(const void* loc, const char** name, const unsigned short** sb) {
  const struct xloc* l = resolve(loc);
  int d = l->def[CAT_COLLATE];
  const unsigned char* k;

  if (d < 0)
    return -1;
  k = lkind[ldefs[d].codeset];
  if (!k[0]) /* a code set whose characters are not known, such as CP1131: by value */
    return -1;
  *name = l->name[CAT_COLLATE];
  *sb = k[0] == 3 ? lsb[k[1]] : 0;
  return d;
}

/* ---- localeconv and nl_langinfo ---- */

struct lconv* localeconv_l(void* loc) {
  struct xloc* l = (struct xloc*)resolve(loc);
  int nd = l->def[CAT_NUMERIC], md = l->def[CAT_MONETARY];
  struct lconv c = {".", "", "", "", "", "", "", "", "", "", 127, 127, 127, 127, 127, 127, 127, 127,
                    127, 127, 127, 127, 127, 127};

  if (nd >= 0) {
    const struct lnum* n = &lnum[ldefs[nd].num];

    c.decimal_point = (char*)str(n->dp);
    c.thousands_sep = (char*)str(n->ts);
    c.grouping = (char*)str(n->grp);
  }
  if (md >= 0) {
    const struct lmon* m = &lmon[ldefs[md].mon];

    c.int_curr_symbol = (char*)str(m->ics);
    c.currency_symbol = (char*)str(m->cs);
    c.mon_decimal_point = (char*)str(m->mdp);
    c.mon_thousands_sep = (char*)str(m->mts);
    c.mon_grouping = (char*)str(m->mgrp);
    c.positive_sign = (char*)str(m->ps);
    c.negative_sign = (char*)str(m->ns);
    c.int_frac_digits = m->n[0];
    c.frac_digits = m->n[1];
    c.p_cs_precedes = c.int_p_cs_precedes = m->n[2];
    c.p_sep_by_space = c.int_p_sep_by_space = m->n[3];
    c.n_cs_precedes = c.int_n_cs_precedes = m->n[4];
    c.n_sep_by_space = c.int_n_sep_by_space = m->n[5];
    c.p_sign_posn = c.int_p_sign_posn = m->n[6];
    c.n_sign_posn = c.int_n_sign_posn = m->n[7];
  }
  l->conv = c; /* threads that share the locale write the same values */
  return &l->conv;
}

struct lconv* localeconv(void) {
  return localeconv_l(MRUN_CURRENT_LOCALE);
}

/* The items of <langinfo.h> in the order of their numbers; the C locale of Darwin. */
static const char* const langinfo[] = {
    "US-ASCII", "%a %b %e %H:%M:%S %Y", "%m/%d/%y", "%H:%M:%S", "%I:%M:%S %p", "AM", "PM",
    "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday",
    "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat",
    "January", "February", "March", "April", "May", "June", "July", "August", "September", "October",
    "November", "December",
    "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec",
    "", "", "", "", "",
    ".", "", "^[yY]", "^[nN]", "", "", "", "md"};

/* The line of an LC_TIME file (ltime) for an item; -1 if the item is not in it. */
static int time_index(int item) {
  switch (item) {
    case 1: return 40;  /* D_T_FMT */
    case 2: return 39;  /* D_FMT */
    case 3: return 38;  /* T_FMT */
    case 4: return 44;  /* T_FMT_AMPM */
    case 5: return 41;  /* AM_STR */
    case 6: return 42;  /* PM_STR */
    case 57: return 43; /* D_MD_ORDER */
  }
  if (item >= 7 && item <= 13)
    return 31 + item - 7; /* DAY_n */
  if (item >= 14 && item <= 20)
    return 24 + item - 14; /* ABDAY_n */
  if (item >= 21 && item <= 32)
    return 12 + item - 21; /* MON_n */
  if (item >= 33 && item <= 44)
    return item - 33; /* ABMON_n */
  return -1;
}

char* nl_langinfo_l(int item, void* loc) {
  struct xloc* l = (struct xloc*)resolve(loc);
  int d;

  if (item < 0 || item >= (int)(sizeof langinfo / sizeof *langinfo))
    return (char*)"";
  if (item == 0) { /* CODESET */
    d = l->def[CAT_CTYPE];
    return (char*)(d >= 0 ? str(ldefs[d].suffix) : langinfo[0]);
  }
  if (time_index(item) >= 0) {
    d = l->def[CAT_TIME];
    return (char*)(d >= 0 ? str(ltime[ldefs[d].time][time_index(item)]) : langinfo[item]);
  }
  if (item == 50 || item == 51) { /* RADIXCHAR, THOUSEP */
    d = l->def[CAT_NUMERIC];
    if (d < 0)
      return (char*)langinfo[item];
    return (char*)str(item == 50 ? lnum[ldefs[d].num].dp : lnum[ldefs[d].num].ts);
  }
  if (item >= 52 && item <= 55) { /* YESEXPR, NOEXPR, YESSTR, NOSTR */
    d = l->def[CAT_MESSAGES];
    return (char*)(d >= 0 ? str(lmsg[ldefs[d].msg][item - 52]) : langinfo[item]);
  }
  if (item == 56) { /* CRNCYSTR: the sign for the position of the symbol, then the symbol */
    const struct lmon* m;
    const char* cs;
    char pos;

    d = l->def[CAT_MONETARY];
    if (d < 0)
      return (char*)"";
    m = &lmon[ldefs[d].mon];
    cs = str(m->cs);
    pos = m->n[2];
    if (!*cs || pos != m->n[4] || strlen(cs) > sizeof l->crncy - 2)
      return (char*)cs;
    l->crncy[0] = pos == 1 ? '-' : pos == 0 ? '+' : !strcmp(cs, str(m->mdp)) ? '.' : '-';
    strcpy(l->crncy + 1, cs);
    return l->crncy;
  }
  return (char*)langinfo[item];
}

char* nl_langinfo(int item) {
  return nl_langinfo_l(item, MRUN_CURRENT_LOCALE);
}
