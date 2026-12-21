/* Locales: setlocale, the POSIX 2008 locale objects, localeconv, nl_langinfo and the Unicode data of the UTF-8
   locales. Names that exist: "C" and "POSIX" (ASCII; Darwin's C locale passes every byte through as one
   character), "UTF-8" and "C.UTF-8", and <language>[_<TERRITORY>][@<modifier>].UTF-8. Everything else is
   unknown, and setlocale returns NULL for it. The categories have no other data than the code set and the
   numeric and monetary data of the English locales: a locale of another language formats numbers and dates
   as the C locale does. */
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include "emu-locale.h"

extern int __mb_cur_max;
extern int pthread_key_create(unsigned long*, void (*)(void*));
extern int pthread_setspecific(unsigned long, const void*);
extern void* pthread_getspecific(unsigned long);

#define NCAT 6
/* The index of a category in struct xloc is its LC_* value minus 1: collate, ctype, monetary, numeric, time,
   messages. */
#define CAT_CTYPE 1
#define CAT_MONETARY 2
#define CAT_NUMERIC 3
#define NAMELEN 40
#define GLOBAL_LOCALE ((void*)-1)

/* A locale: the name of every category and what it means (0: C, 1: UTF-8, 2: UTF-8 of English). */
struct xloc {
  char name[NCAT][NAMELEN];
  unsigned char kind[NCAT];
};

static const struct xloc c_locale = {{"C", "C", "C", "C", "C", "C"}, {0}};
static struct xloc global_locale = {{"C", "C", "C", "C", "C", "C"}, {0}};
static volatile int state_lock;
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

static const struct xloc* thread_locale(void) {
  const struct xloc* l = thread_key_made ? pthread_getspecific(thread_key) : 0;

  return l ? l : &global_locale;
}

static const struct xloc* resolve(const void* l) {
  if (!l)
    return &c_locale;
  if (l == GLOBAL_LOCALE)
    return &global_locale;
  if (l == EMU_CURRENT_LOCALE)
    return thread_locale();
  return l;
}

static int utf8_of(const void* l) {
  return resolve(l)->kind[CAT_CTYPE] != 0;
}

static const struct emu_locale_ops ops = {utf8_of, ucd_flags, ucd_upper, ucd_lower};

/* The kind of a locale name, or -1 if it does not exist. */
static int parse_name(const char* n) {
  size_t len = strlen(n), i = 0;
  int english;

  if (len >= NAMELEN)
    return -1;
  if (!strcmp(n, "C") || !strcmp(n, "POSIX"))
    return 0;
  if (!strcmp(n, "UTF-8") || !strcmp(n, "C.UTF-8"))
    return 1;
  if (len < 9 || strcmp(n + len - 6, ".UTF-8"))
    return -1;
  while (i < len && n[i] >= 'a' && n[i] <= 'z')
    i++;
  if (i < 2 || i > 3)
    return -1;
  english = i == 2 && n[0] == 'e' && n[1] == 'n';
  if (n[i] == '_') {
    if (!(n[i + 1] >= 'A' && n[i + 1] <= 'Z' && n[i + 2] >= 'A' && n[i + 2] <= 'Z'))
      return -1;
    i += 3;
  }
  if (n[i] == '@') {
    size_t j = ++i;

    while (n[i] >= 'a' && n[i] <= 'z')
      i++;
    if (i == j)
      return -1;
  }
  if (i != len - 6)
    return -1;
  return english ? 2 : 1;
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
  emu_locale_ops = &ops;
}

static void set_cat(struct xloc* l, int cat, const char* name, int kind) {
  strcpy(l->name[cat], strcmp(name, "POSIX") ? name : "C");
  l->kind[cat] = (unsigned char)kind;
}

/* Name and kind of a category for the argument of setlocale or newlocale; "" is the environment. */
static int lookup(int cat, const char* name, const char** out) {
  if (!*name)
    name = env_locale(cat);
  *out = name;
  return parse_name(name);
}

static void update_mb_cur_max(void) {
  __mb_cur_max = global_locale.kind[CAT_CTYPE] ? 6 : 1;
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
  int kind[NCAT], from, to;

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
      kind[i] = parse_name(p);
      if (kind[i] < 0 || (i == NCAT - 1 && strchr(p, '/')))
        return 0;
      p = e + 1;
    }
  } else {
    for (int i = from; i < to; i++)
      if ((kind[i] = lookup(i, name, &nm[i])) < 0) {
        errno = ENOENT;
        return 0;
      }
  }
  emu_lock(&state_lock);
  for (int i = from; i < to; i++) {
    set_cat(&global_locale, i, nm[i], kind[i]);
    if (kind[i])
      install();
  }
  update_mb_cur_max();
  emu_unlock(&state_lock);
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
    int k;

    if (!(mask >> b & 1))
      continue;
    if ((k = lookup(mask_cat[b], name, &nm)) < 0) {
      errno = ENOENT;
      return 0;
    }
    set_cat(&t, mask_cat[b], nm, k);
    if (k)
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
  void* prev = thread_key_made ? pthread_getspecific(thread_key) : 0;

  if (!prev)
    prev = GLOBAL_LOCALE;
  if (!l)
    return prev;
  if (!thread_key_made) {
    emu_lock(&state_lock);
    if (!thread_key_made && !pthread_key_create(&thread_key, 0))
      thread_key_made = 1;
    emu_unlock(&state_lock);
    if (!thread_key_made) {
      errno = ENOMEM;
      return 0;
    }
  }
  if (l != GLOBAL_LOCALE && resolve(l)->kind[CAT_CTYPE])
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

/* ---- localeconv and nl_langinfo ---- */

/* struct lconv of Darwin: ten strings, then fourteen char fields. */
struct lconv {
  char *decimal_point, *thousands_sep, *grouping, *int_curr_symbol, *currency_symbol, *mon_decimal_point,
      *mon_thousands_sep, *mon_grouping, *positive_sign, *negative_sign;
  char int_frac_digits, frac_digits, p_cs_precedes, p_sep_by_space, n_cs_precedes, n_sep_by_space,
      p_sign_posn, n_sign_posn, int_p_cs_precedes, int_n_cs_precedes, int_p_sep_by_space,
      int_n_sep_by_space, int_p_sign_posn, int_n_sign_posn;
};

struct lconv* localeconv_l(void* loc) {
  static struct lconv lc;
  const struct xloc* l = resolve(loc);
  int num_en = l->kind[CAT_NUMERIC] == 2, mon_en = l->kind[CAT_MONETARY] == 2;
  struct lconv c = {".", "", "", "", "", "", "", "", "", "", 127, 127, 127, 127, 127, 127, 127, 127,
                    127, 127, 127, 127, 127, 127};

  if (num_en) {
    c.thousands_sep = ",";
    c.grouping = "\3\3";
  }
  if (mon_en) {
    c.int_curr_symbol = "USD ";
    c.currency_symbol = "$";
    c.mon_decimal_point = ".";
    c.mon_thousands_sep = ",";
    c.mon_grouping = "\3\3";
    c.negative_sign = "-";
    c.int_frac_digits = c.frac_digits = 2;
    c.p_cs_precedes = c.n_cs_precedes = 1;
    c.p_sep_by_space = c.n_sep_by_space = 0;
    c.p_sign_posn = c.n_sign_posn = 1;
    c.int_p_cs_precedes = c.int_n_cs_precedes = 1;
    c.int_p_sep_by_space = c.int_n_sep_by_space = 1;
    c.int_p_sign_posn = c.int_n_sign_posn = 1;
  }
  lc = c;
  return &lc;
}

struct lconv* localeconv(void) {
  return localeconv_l(EMU_CURRENT_LOCALE);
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

char* nl_langinfo_l(int item, void* loc) {
  const struct xloc* l = resolve(loc);

  if (item < 0 || item >= (int)(sizeof langinfo / sizeof *langinfo))
    return (char*)"";
  if (item == 0 && l->kind[CAT_CTYPE])
    return (char*)"UTF-8";
  if (item == 51 && l->kind[CAT_NUMERIC] == 2) /* THOUSEP */
    return (char*)",";
  if (item == 56 && l->kind[CAT_MONETARY] == 2) /* CRNCYSTR */
    return (char*)"-$";
  return (char*)langinfo[item];
}

char* nl_langinfo(int item) {
  return nl_langinfo_l(item, EMU_CURRENT_LOCALE);
}
