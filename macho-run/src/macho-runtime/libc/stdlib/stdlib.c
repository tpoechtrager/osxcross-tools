/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* Integer arithmetic, conversion of strings to numbers and bsearch.
   tools/split-libc.py cuts one unit per global function out of this file. */
#include "../libc-shared.h"

int abs(int x) {
  return x < 0 ? -x : x;
}

long labs(long x) {
  return x < 0 ? -x : x;
}

long long llabs(long long x) {
  return x < 0 ? -x : x;
}

/* The structures of Darwin's stdlib.h and inttypes.h: quotient first. Division truncates toward zero. */
div_t div(int a, int b) {
  div_t r = {a / b, a % b};
  return r;
}

ldiv_t ldiv(long a, long b) {
  ldiv_t r = {a / b, a % b};
  return r;
}

lldiv_t lldiv(long long a, long long b) {
  lldiv_t r = {a / b, a % b};
  return r;
}

imaxdiv_t imaxdiv(intmax_t a, intmax_t b) {
  imaxdiv_t r = {a / b, a % b};
  return r;
}

/* The common part of strtol and strtoul. maxv is the largest value of the type; the result is returned as the bit
   pattern of the (possibly negative) value, with maxv or the minimum value on overflow and ERANGE in errno. */
static unsigned long long strto_core(const char* s, char** e, int base, unsigned long long maxv, int issigned) {
  const char* p = s;
  unsigned long long r = 0, limit, cutoff;
  int neg = 0, any = 0, over = 0, cutlim;

  if (base < 0 || base == 1 || base > 36) {
    errno = EINVAL;
    if (e)
      *e = (char*)s;
    return 0;
  }

  while (isspace((unsigned char)*p))
    p++;
  if (*p == '-' || *p == '+')
    neg = *p++ == '-';
  if ((base == 0 || base == 16) && p[0] == '0' && (p[1] == 'x' || p[1] == 'X') && isxdigit((unsigned char)p[2]))
    p += 2, base = 16;
  else if (base == 0)
    base = p[0] == '0' ? 8 : 10;

  limit = issigned && neg ? maxv + 1 : maxv;
  cutoff = limit / base;
  cutlim = (int)(limit % base);

  for (;; p++) {
    int d;

    if (*p >= '0' && *p <= '9')
      d = *p - '0';
    else if (*p >= 'a' && *p <= 'z')
      d = *p - 'a' + 10;
    else if (*p >= 'A' && *p <= 'Z')
      d = *p - 'A' + 10;
    else
      break;
    if (d >= base)
      break;
    any = 1;

    if (over || r > cutoff || (r == cutoff && d > cutlim))
      over = 1;
    else
      r = r * base + d;
  }

  if (e)
    *e = (char*)(any ? p : s);

  if (!any) /* Darwin reports "no conversion" in errno, which glibc does not */
    errno = EINVAL;

  if (over) {
    errno = ERANGE;
    return issigned && neg ? 0 - (maxv + 1) : maxv;
  }

  return neg ? 0 - r : r;
}

unsigned long long strtoull(const char* s, char** e, int b) {
  return strto_core(s, e, b, ~0ULL, 0);
}

long long strtoll(const char* s, char** e, int b) {
  return (long long)strto_core(s, e, b, 0x7fffffffffffffffULL, 1);
}

unsigned long strtoul(const char* s, char** e, int b) {
  return (unsigned long)strto_core(s, e, b, ~0UL, 0);
}

long strtol(const char* s, char** e, int b) {
  return (long)strto_core(s, e, b, (unsigned long)LONG_MAX, 1);
}

intmax_t strtoimax(const char* s, char** e, int b) {
  return (intmax_t)strto_core(s, e, b, 0x7fffffffffffffffULL, 1);
}

uintmax_t strtoumax(const char* s, char** e, int b) {
  return (uintmax_t)strto_core(s, e, b, ~0ULL, 0);
}

long long strtoq(const char* s, char** e, int b) {
  return strtoll(s, e, b);
}

unsigned long long strtouq(const char* s, char** e, int b) {
  return strtoull(s, e, b);
}

double atof(const char* s) {
  return strtod(s, 0);
}

int atoi(const char* s) {
  return (int)strtol(s, 0, 10);
}

long atol(const char* s) {
  return strtol(s, 0, 10);
}

long long atoll(const char* s) {
  return strtoll(s, 0, 10);
}

void* bsearch(const void* key, const void* base, size_t n, size_t sz,
              int (*cmp)(const void*, const void*)) {
  size_t lo = 0, hi = n;

  while (lo < hi) {
    size_t mid = lo + (hi - lo) / 2;
    const char* p = (const char*)base + mid * sz;
    int c = cmp(key, p);

    if (!c)
      return (void*)p;
    if (c < 0)
      hi = mid;
    else
      lo = mid + 1;
  }

  return 0;
}
