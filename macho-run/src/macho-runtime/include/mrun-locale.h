/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The link between the locale-independent parts of the C library (ctype-locale.c, multibyte.c, wchar-string.c)
   and the locale state (locale.c). A program that never selects a locale does not link locale.c, and everything
   stays in the C locale. */
#include <stddef.h>

/* The locale of the calling thread (uselocale), else the global one. Passed where a locale_t is expected. A
   locale_t of NULL is the C locale and LC_GLOBAL_LOCALE is (locale_t)-1, as on Darwin. */
#define MRUN_CURRENT_LOCALE ((void*)-2)

/* The lines of an LC_TIME file that ops->time gives: the first of the 12 month names and of the 7 day names, short
   and long, and the formats. */
enum {
  MRUN_TIME_ABMON = 0,
  MRUN_TIME_MON = 12,
  MRUN_TIME_ABDAY = 24,
  MRUN_TIME_DAY = 31,
  MRUN_TIME_X = 38,    /* %X */
  MRUN_TIME_DATE = 39, /* %x */
  MRUN_TIME_C = 40,    /* %c */
  MRUN_TIME_AM = 41,
  MRUN_TIME_PM = 42,
  MRUN_TIME_AMPM = 44  /* %r */
};

/* How the characters of a locale work (the low byte of ops->ctype). */
#define MRUN_CT_NONE 0  /* a byte is a character of the same value (the C locale, and code sets without support) */
#define MRUN_CT_UTF8 1
#define MRUN_CT_ASCII 2 /* bytes above 127 are invalid */
#define MRUN_CT_SB 3    /* a single-byte code set: a byte is a character of the same value, its class is from a table */
/* The multibyte code sets of Asia, with the characters of Darwin: the wchar_t is the bytes as one number. Their
   classes are those of the C locale. */
#define MRUN_CT_EUC2 4   /* eucCN, GB2312, eucKR and CP949: lead byte 0xa1 to 0xff and a byte */
#define MRUN_CT_EUCJP 5  /* eucJP, with the single shifts 0x8e (one more byte) and 0x8f (two) */
#define MRUN_CT_SJIS 6
#define MRUN_CT_GBK 7
#define MRUN_CT_GB18030 8 /* two or four bytes */
#define MRUN_CT_BIG5 9

/* MB_CUR_MAX of a code set (the low byte of the result of ctype). */
static inline int mrun_mb_cur_max(int kind) {
  switch (kind & 255) {
    case MRUN_CT_UTF8:
    case MRUN_CT_GB18030:
      return 4;
    case MRUN_CT_EUCJP:
      return 3;
    case MRUN_CT_EUC2:
    case MRUN_CT_SJIS:
    case MRUN_CT_GBK:
    case MRUN_CT_BIG5:
      return 2;
  }
  return 1;
}

struct mrun_locale_ops {
  int (*ctype)(const void* loc);                 /* MRUN_CT_*, and the table of MRUN_CT_SB in the next byte */
  unsigned (*flags)(const void* loc, int c);     /* class bits (<runetype.h>, with the column width) of c above 127 */
  int (*upper)(const void* loc, int c);          /* case mapping of c above 127 */
  int (*lower)(const void* loc, int c);
  /* strcoll and strxfrm (wide: wcscoll and wcsxfrm) of a locale; 0 if it collates by value (collate.c) */
  int (*collate)(const void* loc, const void* a, const void* b, int wide, int* result);
  int (*transform)(const void* loc, const void* s, int wide, void* dst, size_t n, size_t* len);
  const char* (*radix)(const void* loc);         /* the decimal point of LC_NUMERIC */
  /* The string MRUN_TIME_* + i of LC_TIME; NULL in the C locale. */
  const char* (*time)(const void* loc, int i);
  /* The thousands separator and the grouping of LC_NUMERIC, as in struct lconv. */
  const char* (*grouping)(const void* loc, const char** separator);
};
extern const struct mrun_locale_ops* mrun_locale_ops;

int mrun_collate(const void* loc, const void* a, const void* b, int wide, int* result);
int mrun_transform(const void* loc, const void* s, int wide, void* dst, size_t n, size_t* len);
/* The LC_COLLATE of a locale: a number for it, its name and, for a single-byte code set, the code points of the
   bytes above 127 (0xffff: none). -1 for C and POSIX. */
int mrun_collate_locale(const void* loc, const char** name, const unsigned short** sb);

static inline int mrun_locale_ctype(const void* loc) {
  return mrun_locale_ops ? mrun_locale_ops->ctype(loc) & 255 : MRUN_CT_NONE;
}

static inline int mrun_utf8_locale(const void* loc) {
  return mrun_locale_ctype(loc) == MRUN_CT_UTF8;
}

/* The LC_TIME string of a locale, or FALLBACK (that of C). */
static inline const char* mrun_time_string(const void* loc, int i, const char* fallback) {
  const char* s = mrun_locale_ops ? mrun_locale_ops->time(loc, i) : 0;

  return s ? s : fallback;
}

/* The decimal point that printf, scanf and strtod use. */
static inline const char* mrun_radix(const void* loc) {
  return mrun_locale_ops ? mrun_locale_ops->radix(loc) : ".";
}
