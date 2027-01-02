/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* Character classes and case mapping by locale: the functions behind the ctype and wctype inlines of the SDK,
   wcwidth and the wctype/wctrans names. The C locale has the ASCII table of _DefaultRuneLocale (ctype.c). A
   UTF-8 locale also knows the code points above 127, and treats the bytes 128 to 255 as the code points
   U+0080 to U+00FF, as Darwin does. The Unicode data comes with locale.c through mrun_locale_ops. */
#define _DONT_USE_CTYPE_INLINE_
#include <ctype.h>
#include <runetype.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>
#include "mrun-locale.h"

const struct mrun_locale_ops* mrun_locale_ops;

_RuneLocale* _CurrentRuneLocale = &_DefaultRuneLocale;

static unsigned runetype(int c, const void* l) {
  if (c < 0)
    return 0;
  if (c < 128)
    return _DefaultRuneLocale.__runetype[c];
  if (!mrun_locale_ops)
    return 0;
  return mrun_locale_ops->flags(l, c);
}

/* Sign extended like the result on macOS 26: the width bits are the top bits of the 32 bit class. */
unsigned long ___runetype_l(int c, void* l) {
  return (unsigned long)(long)(int)runetype(c, l);
}

unsigned long ___runetype(int c) {
  return (unsigned long)(long)(int)runetype(c, MRUN_CURRENT_LOCALE);
}

int __maskrune_l(int c, unsigned long f, void* l) {
  return (int)(runetype(c, l) & f);
}

int __maskrune(int c, unsigned long f) {
  return (int)(runetype(c, MRUN_CURRENT_LOCALE) & f);
}

static int mapcase(int c, int upper, const void* l) {
  if (c < 0)
    return c;
  if (c < 128)
    return upper ? _DefaultRuneLocale.__mapupper[c] : _DefaultRuneLocale.__maplower[c];
  if (!mrun_locale_ops)
    return c;
  return upper ? mrun_locale_ops->upper(l, c) : mrun_locale_ops->lower(l, c);
}

int ___toupper_l(int c, void* l) {
  return mapcase(c, 1, l);
}

int ___tolower_l(int c, void* l) {
  return mapcase(c, 0, l);
}

int ___toupper(int c) {
  return mapcase(c, 1, MRUN_CURRENT_LOCALE);
}

int ___tolower(int c) {
  return mapcase(c, 0, MRUN_CURRENT_LOCALE);
}

int __toupper(int c) {
  return mapcase(c, 1, MRUN_CURRENT_LOCALE);
}

int __tolower(int c) {
  return mapcase(c, 0, MRUN_CURRENT_LOCALE);
}

int __toupper_l(int c, void* l) {
  return mapcase(c, 1, l);
}

int __tolower_l(int c, void* l) {
  return mapcase(c, 0, l);
}

/* The inline __wcwidth of <_ctype.h>: the width bits of the class, else 1 for a printable character. */
static int width(int c, const void* l) {
  unsigned x;

  if (c == 0)
    return 0;
  x = runetype(c, l) & (_CTYPE_SWM | _CTYPE_R);
  if (x & _CTYPE_SWM)
    return (int)((x & _CTYPE_SWM) >> _CTYPE_SWS);
  return x & _CTYPE_R ? 1 : -1;
}

int wcwidth(wchar_t c) {
  return width(c, MRUN_CURRENT_LOCALE);
}

int wcwidth_l(wchar_t c, void* l) {
  return width(c, l);
}

static int swidth(const wchar_t* s, size_t n, const void* l) {
  int total = 0;

  for (; n && *s; n--, s++) {
    int w = width(*s, l);

    if (w < 0)
      return -1;
    total += w;
  }
  return total;
}

int wcswidth(const wchar_t* s, size_t n) {
  return swidth(s, n, MRUN_CURRENT_LOCALE);
}

int wcswidth_l(const wchar_t* s, size_t n, void* l) {
  return swidth(s, n, l);
}

/* The class names of wctype. The values are the masks of <runetype.h>, which iswctype (an inline of the SDK)
   passes to __istype. */
static const struct {
  const char* name;
  unsigned long mask;
} classes[] = {{"alnum", _CTYPE_A | _CTYPE_D}, {"alpha", _CTYPE_A},    {"blank", _CTYPE_B},
               {"cntrl", _CTYPE_C},            {"digit", _CTYPE_D},    {"graph", _CTYPE_G},
               {"lower", _CTYPE_L},            {"print", _CTYPE_R},    {"punct", _CTYPE_P},
               {"space", _CTYPE_S},            {"upper", _CTYPE_U},    {"xdigit", _CTYPE_X},
               {"ideogram", _CTYPE_I},         {"phonogram", _CTYPE_Q}, {"special", _CTYPE_T},
               {"number", _CTYPE_D},           {"hexnumber", _CTYPE_X}, {"rune", 0xfffffff0UL}};

wctype_t wctype(const char* name) {
  for (unsigned i = 0; i < sizeof classes / sizeof classes[0]; i++)
    if (!strcmp(name, classes[i].name))
      return classes[i].mask;
  return 0;
}

wctype_t wctype_l(const char* name, void* l) {
  (void)l;
  return wctype(name);
}

/* 1 is toupper, 2 is tolower. */
wctrans_t wctrans(const char* name) {
  if (!strcmp(name, "toupper"))
    return 1;
  if (!strcmp(name, "tolower"))
    return 2;
  return 0;
}

wctrans_t wctrans_l(const char* name, void* l) {
  (void)l;
  return wctrans(name);
}

wint_t towctrans_l(wint_t c, wctrans_t t, void* l) {
  if (t == 1)
    return mapcase(c, 1, l);
  if (t == 2)
    return mapcase(c, 0, l);
  return c;
}

wint_t towctrans(wint_t c, wctrans_t t) {
  return towctrans_l(c, t, MRUN_CURRENT_LOCALE);
}

/* The next code point after c that is in the class, or -1 (WEOF). */
wint_t nextwctype_l(wint_t c, wctype_t t, void* l) {
  for (unsigned long n = (unsigned long)c + 1; n <= 0x10ffff; n++)
    if (runetype((int)n, l) & t)
      return (wint_t)n;
  return (wint_t)-1;
}

wint_t nextwctype(wint_t c, wctype_t t) {
  return nextwctype_l(c, t, MRUN_CURRENT_LOCALE);
}

/* The out-of-line versions of the inlines of <wctype.h>, for programs built without them. */
#define CLASS(name, mask)                                                                                    \
  int name(wint_t c) {                                                                                       \
    return !!(runetype(c, MRUN_CURRENT_LOCALE) & (mask));                                                    \
  }                                                                                                          \
  int name##_l(wint_t c, void* l) {                                                                          \
    return !!(runetype(c, l) & (mask));                                                                      \
  }
/* Digits and hex digits are ASCII only, whatever the locale (the inlines use __isctype, which has no locale). */
#define CLASS_ASCII(name, mask)                                                                              \
  int name(wint_t c) {                                                                                       \
    return c >= 0 && c < 128 && (_DefaultRuneLocale.__runetype[c] & (mask));                                 \
  }                                                                                                          \
  int name##_l(wint_t c, void* l) {                                                                          \
    (void)l;                                                                                                 \
    return name(c);                                                                                          \
  }
CLASS(iswalnum, _CTYPE_A | _CTYPE_D)
CLASS(iswalpha, _CTYPE_A)
CLASS(iswblank, _CTYPE_B)
CLASS(iswcntrl, _CTYPE_C)
CLASS_ASCII(iswdigit, _CTYPE_D)
CLASS(iswgraph, _CTYPE_G)
CLASS(iswlower, _CTYPE_L)
CLASS(iswprint, _CTYPE_R)
CLASS(iswpunct, _CTYPE_P)
CLASS(iswspace, _CTYPE_S)
CLASS(iswupper, _CTYPE_U)
CLASS_ASCII(iswxdigit, _CTYPE_X)
CLASS_ASCII(iswhexnumber, _CTYPE_X)
CLASS_ASCII(iswnumber, _CTYPE_D)
CLASS(iswideogram, _CTYPE_I)
CLASS(iswphonogram, _CTYPE_Q)
CLASS(iswspecial, _CTYPE_T)
CLASS(iswrune, 0xfffffff0UL)

int iswascii(wint_t c) {
  return (c & ~0x7f) == 0;
}

int iswctype_l(wint_t c, wctype_t t, void* l) {
  return !!(runetype(c, l) & t);
}

int iswctype(wint_t c, wctype_t t) {
  return iswctype_l(c, t, MRUN_CURRENT_LOCALE);
}

wint_t towlower_l(wint_t c, void* l) {
  return mapcase(c, 0, l);
}

wint_t towlower(wint_t c) {
  return mapcase(c, 0, MRUN_CURRENT_LOCALE);
}

wint_t towupper_l(wint_t c, void* l) {
  return mapcase(c, 1, l);
}

wint_t towupper(wint_t c) {
  return mapcase(c, 1, MRUN_CURRENT_LOCALE);
}
