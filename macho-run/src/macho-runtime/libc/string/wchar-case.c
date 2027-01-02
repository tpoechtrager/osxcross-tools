/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* Wide character strings that <wchar.h> and <inttypes.h> declare beyond wchar-string.c: comparison without case,
   the copies that return the end, and the intmax_t conversions. */
#include <inttypes.h>
#include <stddef.h>
#include <wchar.h>
#include <wctype.h>
#include <xlocale.h>

int wcsncasecmp_l(const wchar_t* a, const wchar_t* b, size_t n, locale_t loc) {
  for (; n; a++, b++, n--) {
    wint_t x = towlower_l(*a, loc), y = towlower_l(*b, loc);

    if (x != y)
      return x - y;

    if (!x)
      break;
  }

  return 0;
}

int wcscasecmp_l(const wchar_t* a, const wchar_t* b, locale_t loc) {
  return wcsncasecmp_l(a, b, (size_t)-1, loc);
}

int wcsncasecmp(const wchar_t* a, const wchar_t* b, size_t n) {
  return wcsncasecmp_l(a, b, n, uselocale((locale_t)0));
}

int wcscasecmp(const wchar_t* a, const wchar_t* b) {
  return wcscasecmp_l(a, b, uselocale((locale_t)0));
}

wchar_t* wcpcpy(wchar_t* d, const wchar_t* s) {
  while ((*d = *s++))
    d++;
  return d;
}

/* Returns the first null it wrote, or d + n if the source did not fit. */
wchar_t* wcpncpy(wchar_t* d, const wchar_t* s, size_t n) {
  size_t i = 0, len;

  for (; i < n && s[i]; i++)
    d[i] = s[i];
  len = i;

  for (; i < n; i++)
    d[i] = 0;

  return d + len;
}

/* intmax_t and long long have 64 bits on every Darwin target. */
intmax_t wcstoimax(const wchar_t* s, wchar_t** end, int base) {
  return wcstoll(s, end, base);
}

uintmax_t wcstoumax(const wchar_t* s, wchar_t** end, int base) {
  return wcstoull(s, end, base);
}

intmax_t wcstoimax_l(const wchar_t* s, wchar_t** end, int base, locale_t loc) {
  return wcstoll_l(s, end, base, loc);
}

uintmax_t wcstoumax_l(const wchar_t* s, wchar_t** end, int base, locale_t loc) {
  return wcstoull_l(s, end, base, loc);
}
