/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The printf engine of the C library: __mrun_vformat writes the formatted text in pieces through a callback, so that
   vfprintf, vsnprintf, vdprintf and the others share it (libc/stdio/printf.c). __mrun_vwformat is the same engine for a wide
   format and wide output (libc/stdio/stdio-wide.c): widths, precisions and %n count wide characters. Floating point values are
   converted exactly: the binary value is expanded into decimal digits and then rounded to the precision with ties to
   even, which is what Darwin's libc (gdtoa) and glibc do in the default rounding mode. */
#include <errno.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "mrun-wformat.h"

#include "mrun-locale.h"

typedef void (*mrun_put_fn)(void*, const char*, size_t);
typedef void (*mrun_wput_fn)(void*, const int*, size_t);
int __mrun_vformat(mrun_put_fn put, void* ctx, const char* f, va_list ap);
int __mrun_vwformat(mrun_wput_fn wput, void* ctx, const int* wf, va_list ap);

extern size_t mbrtowc(int*, const char*, size_t, void*);
extern int btowc(int);

#define F_MINUS 1
#define F_PLUS 2
#define F_SPACE 4
#define F_ALT 8
#define F_ZERO 16
#define F_GROUP 32 /* thousands separators */

#if __LDBL_MANT_DIG__ == 64
#define DMAX 11600 /* digits of 2^-16445, the smallest x87 value, with 64 significant bits */
#else
#define DMAX 800 /* digits of the smallest double, 2^-1074, with 53 significant bits */
#endif
#define NLIMB (DMAX / 9 + 4)

struct out {
  mrun_put_fn put;
  mrun_wput_fn wput; /* wide output, if wf is set */
  const int* wf;     /* the wide format; NULL for narrow output */
  const char* f0;    /* the start of the format that is parsed */
  void* ctx;
  size_t n;
  int err;
  const char* lit; /* literal text before the current conversion, written with its first output */
  size_t litn;
};

static void emit_lit(struct out* o) {
  size_t k = o->litn;

  if (!k)
    return;
  o->litn = 0;

  if (o->wf)
    o->wput(o->ctx, o->wf + (o->lit - o->f0), k);
  else
    o->put(o->ctx, o->lit, k);
  o->n += k;
}

/* Wide characters, for wide output only. */
static void emit_wide(struct out* o, const int* p, size_t n) {
  emit_lit(o);

  if (n) {
    o->wput(o->ctx, p, n);
    o->n += n;
  }
}

/* Text of a conversion. For wide output every byte is one character (digits, signs, padding). */
static void emit(struct out* o, const char* p, size_t n) {
  emit_lit(o);

  if (!o->wf) {
    if (n) {
      o->put(o->ctx, p, n);
      o->n += n;
    }
    return;
  }

  while (n) {
    int w[32];
    size_t k = n < 32 ? n : 32, i;

    for (i = 0; i < k; i++)
      w[i] = (unsigned char)p[i];
    emit_wide(o, w, k);
    p += k;
    n -= k;
  }
}

static void emit_fill(struct out* o, char c, long n) {
  char b[32];

  if (n <= 0)
    return;
  memset(b, c, sizeof b);

  while (n > 0) {
    long k = n < (long)sizeof b ? n : (long)sizeof b;
    emit(o, b, (size_t)k);
    n -= k;
  }
}

/* The separators of the ' flag. */
struct grouping {
  const char* sizes; /* as lconv.grouping; NULL without separators */
  const char* sep;
  int wide;   /* the separator for wide output */
  long width; /* of the separator */
};

static struct grouping grouping_for(const struct out* o, int flags) {
  struct grouping g = {0};
  long long state[2] = {0, 0};

  if (!(flags & F_GROUP) || !mrun_locale_ops)
    return g;
  g.sizes = mrun_locale_ops->grouping(MRUN_CURRENT_LOCALE, &g.sep);

  if (!*g.sizes || !*g.sep) {
    g.sizes = 0;
  } else if (o->wf) {
    g.width = 1;
    if (mbrtowc(&g.wide, g.sep, 4, state) > 4)
      g.wide = ' ';
  } else {
    g.width = (long)strlen(g.sep);
  }

  return g;
}

static void emit_separator(struct out* o, const struct grouping* g) {
  if (o->wf)
    emit_wide(o, &g->wide, 1);
  else
    emit(o, g->sep, (size_t)g->width);
}

/* The number of separators among NDIG digits. *AT: whether one stands right before them. */
static long separators(const struct grouping* g, long ndig, int* at) {
  const char* size = g->sizes;
  long n = 0;

  *at = 0;
  if (!size)
    return 0;

  while (*size > 0 && *size < 127 && ndig >= *size) {
    ndig -= *size;
    if (!ndig) {
      *at = 1;
      break;
    }
    n++;
    if (size[1])
      size++;
  }

  return n;
}

/* A finite or special floating point value: m * 2^e. */
struct fpv {
  int neg;
  int cls; /* 0 finite, 1 infinity, 2 NaN */
  unsigned long long m;
  int e;
  int x87; /* 80-bit long double: %a prints the first hex digit of the 64-bit mantissa, as Darwin does */
};

static void fpv_double(struct fpv* v, double d) {
  unsigned long long b;
  int ex;

  memcpy(&b, &d, sizeof b);
  v->neg = (int)(b >> 63);
  v->x87 = 0;
  ex = (int)((b >> 52) & 0x7ff);
  b &= (1ULL << 52) - 1;
  v->cls = 0;

  if (ex == 0x7ff) {
    v->cls = b ? 2 : 1;
    v->m = 0;
    v->e = 0;
  } else if (ex == 0) {
    v->m = b;
    v->e = -1074;
  } else {
    v->m = b | (1ULL << 52);
    v->e = ex - 1075;
  }
}

#if __LDBL_MANT_DIG__ == 64
static void fpv_ldouble(struct fpv* v, long double d) {
  unsigned short se;
  int ex;

  memcpy(&v->m, &d, 8);
  memcpy(&se, (char*)&d + 8, 2);
  v->neg = se >> 15;
  v->x87 = 1;
  ex = se & 0x7fff;
  v->cls = 0;
  v->e = ex ? ex - 16383 - 63 : 1 - 16383 - 63;

  if (ex == 0x7fff) {
    v->cls = (v->m << 1) ? 2 : 1;
    v->m = 0;
    v->e = 0;
  }
}
#else
static void fpv_ldouble(struct fpv* v, long double d) {
  fpv_double(v, (double)d);
}
#endif

/* ---- exact decimal expansion ---- */

/* value = 0.d[0]d[1]...d[n-1] * 10^pt; n == 0 for zero. The digits have no leading and no trailing zeros. */
struct dec {
  int n, pt;
  char d[DMAX];
};

/* Multiplies a little endian number in base 10^9 by k (below 2^32). */
static int big_mul(unsigned* a, int n, unsigned long long k) {
  unsigned long long carry = 0;
  int i;

  for (i = 0; i < n; i++) {
    unsigned long long t = a[i] * k + carry;
    a[i] = (unsigned)(t % 1000000000u);
    carry = t / 1000000000u;
  }

  while (carry) {
    a[n++] = (unsigned)(carry % 1000000000u);
    carry /= 1000000000u;
  }

  return n;
}

static void dec_from(struct dec* r, const struct fpv* v) {
  unsigned a[NLIMB];
  unsigned long long m = v->m;
  int n = 0, e = v->e, i, len, total;
  char* p = r->d;

  r->n = 0;
  r->pt = 1;

  if (!m)
    return;

  while (m) {
    a[n++] = (unsigned)(m % 1000000000u);
    m /= 1000000000u;
  }

  if (e >= 0) {
    for (; e >= 32; e -= 32)
      n = big_mul(a, n, 1ULL << 32);
    if (e)
      n = big_mul(a, n, 1ULL << e);
  } else {
    /* m * 2^e = m * 5^-e / 10^-e */
    int k = -e;

    for (; k >= 13; k -= 13)
      n = big_mul(a, n, 1220703125ULL);
    for (i = 0; i < k; i++)
      n = big_mul(a, n, 5);
  }

  len = 0;

  {
    unsigned top = a[n - 1];
    char t[10];
    int nt = 0;

    while (top) {
      t[nt++] = (char)('0' + top % 10);
      top /= 10;
    }

    while (nt)
      p[len++] = t[--nt];
  }

  for (i = n - 2; i >= 0; i--) {
    unsigned x = a[i];
    int j;

    for (j = 8; j >= 0; j--) {
      p[len + j] = (char)('0' + x % 10);
      x /= 10;
    }

    len += 9;
  }

  total = len;
  r->pt = e < 0 ? total + v->e : total;

  while (len > 0 && p[len - 1] == '0')
    len--;
  r->n = len;
}

/* Keeps the first keep digits, rounded to nearest, ties to even. keep may be zero or negative. */
static void dec_round(struct dec* r, int keep) {
  int up = 0, i;

  if (keep >= r->n)
    return;
  if (keep < 0) {
    r->n = 0;
    r->pt = 1;
    return;
  }

  if (r->d[keep] > '5')
    up = 1;
  else if (r->d[keep] == '5')
    up = keep + 1 < r->n ? 1 : (keep > 0 && ((r->d[keep - 1] - '0') & 1));

  r->n = keep;

  if (up) {
    for (i = keep - 1; i >= 0 && r->d[i] == '9'; i--)
      ;
    if (i < 0) {
      r->d[0] = '1';
      r->n = 1;
      r->pt++;
    } else {
      r->d[i]++;
      r->n = i + 1;
    }
  } else {
    while (r->n > 0 && r->d[r->n - 1] == '0')
      r->n--;
  }

  if (r->n == 0)
    r->pt = 1;
}

static char dec_digit(const struct dec* r, int i) {
  return i >= 0 && i < r->n ? r->d[i] : '0';
}

/* ---- numbers ---- */

static int utoa_(char* end, unsigned long long v, int base, int upper) {
  const char* dg = upper ? "0123456789ABCDEF" : "0123456789abcdef";
  int n = 0;

  do {
    *--end = dg[v % base];
    v /= base;
    n++;
  } while (v);

  return n;
}

/* sign and prefix come first, then zeros up to the precision, then the digits. Zero padding goes between the prefix
   and the digits; it only applies without a precision. */
static void emit_num(struct out* o, const char* sign, const char* prefix, const char* digits, int ndig, int width,
                     int prec, int flags) {
  struct grouping g = grouping_for(o, flags);
  int at;
  long nsep = separators(&g, ndig, &at);
  long chars = ndig + nsep * g.width;
  long zeros = prec > chars ? prec - chars : 0;
  long len = (long)strlen(sign) + (long)strlen(prefix) + zeros + chars;
  long sp = width > len ? width - len : 0;

  if ((flags & F_ZERO) && !(flags & F_MINUS) && prec < 0) {
    zeros += sp;
    sp = 0;
  }

  if (!(flags & F_MINUS))
    emit_fill(o, ' ', sp);
  emit(o, sign, strlen(sign));
  emit(o, prefix, strlen(prefix));
  emit_fill(o, '0', zeros);

  if (!nsep) {
    emit(o, digits, (size_t)ndig);
  } else {
    for (int i = 0; i < ndig; i++) {
      separators(&g, ndig - i, &at);
      if (i && at)
        emit_separator(o, &g);
      emit(o, digits + i, 1);
    }
  }

  if (flags & F_MINUS)
    emit_fill(o, ' ', sp);
}

static const char* fp_sign(int neg, int flags) {
  return neg ? "-" : (flags & F_PLUS) ? "+" : (flags & F_SPACE) ? " " : "";
}

static void emit_special(struct out* o, const struct fpv* v, int upper, int width, int flags) {
  const char* s = v->cls == 2 ? (upper ? "NAN" : "nan") : (upper ? "INF" : "inf");
  /* A NaN prints without a sign, as in Darwin's libc. */
  const char* sign = v->cls == 2 ? "" : fp_sign(v->neg, flags);

  emit_num(o, sign, "", s, 3, width, -1, flags & ~(F_ZERO | F_GROUP));
}

/* %e, %f, %g and their upper case forms. */
static void fmt_decimal(struct out* o, const struct fpv* v, char conv, int width, int prec, int flags) {
  struct dec r;
  char lc = (char)(conv | 32);
  int upper = conv != lc;
  const char* sign;
  int style, nint, nfrac, point, ex = 0, explen = 0, i;
  char expbuf[12];
  long len, sp, zeros = 0;
  struct grouping g;
  int at;

  if (v->cls) {
    emit_special(o, v, upper, width, flags);
    return;
  }

  sign = fp_sign(v->neg, flags);
  dec_from(&r, v);
  if (prec < 0)
    prec = 6;

  if (lc == 'g') {
    int x, p = prec ? prec : 1;

    dec_round(&r, p);
    x = r.n ? r.pt - 1 : 0;
    style = (x < -4 || x >= p) ? 'e' : 'f';
    prec = style == 'e' ? p - 1 : p - 1 - x;
    if (!(flags & F_ALT)) {
      /* The digits have no trailing zeros, so the fraction ends at the last digit. */
      int need = style == 'e' ? (r.n > 0 ? r.n - 1 : 0) : (r.n - r.pt > 0 ? r.n - r.pt : 0);
      if (need < prec)
        prec = need;
    }
  } else {
    style = lc;
    dec_round(&r, style == 'e' ? prec + 1 : r.pt + prec);
  }

  if (style == 'e') {
    int ae;

    ex = r.n ? r.pt - 1 : 0;
    ae = ex < 0 ? -ex : ex;
    expbuf[explen++] = upper ? 'E' : 'e';
    expbuf[explen++] = ex < 0 ? '-' : '+';
    {
      char t[6];
      int nt = 0;

      do {
        t[nt++] = (char)('0' + ae % 10);
        ae /= 10;
      } while (ae);

      if (nt < 2)
        t[nt++] = '0';
      while (nt)
        expbuf[explen++] = t[--nt];
    }
    nint = 1;
  } else {
    nint = r.pt > 0 ? r.pt : 1;
  }

  nfrac = prec;
  g = grouping_for(o, style == 'f' ? flags : 0);
  point = nfrac > 0 || (flags & F_ALT);
  len = (long)strlen(sign) + nint + separators(&g, nint, &at) * g.width + point + nfrac + explen;
  sp = width > len ? width - len : 0;

  if ((flags & F_ZERO) && !(flags & F_MINUS)) {
    zeros = sp;
    sp = 0;
  }

  if (!(flags & F_MINUS))
    emit_fill(o, ' ', sp);
  emit(o, sign, strlen(sign));
  emit_fill(o, '0', zeros);

  {
    char buf[64];
    int nb = 0;

    /* digit index i of the number: 0.d0d1d2... * 10^pt */
    for (i = 0; i < nint; i++) {
      char c = style == 'e' ? dec_digit(&r, 0) : (r.pt > 0 ? dec_digit(&r, i) : '0');

      if (g.sizes && i && (separators(&g, nint - i, &at), at)) {
        emit(o, buf, (size_t)nb);
        nb = 0;
        emit_separator(o, &g);
      }

      buf[nb++] = c;
      if (nb == (int)sizeof buf) {
        emit(o, buf, (size_t)nb);
        nb = 0;
      }
    }

    emit(o, buf, (size_t)nb);
    nb = 0;
    if (point) {
      const char* rp = mrun_radix(MRUN_CURRENT_LOCALE);

      emit(o, rp, strlen(rp));
    }

    for (i = 0; i < nfrac; i++) {
      int idx = style == 'e' ? i + 1 : r.pt + i;

      buf[nb++] = dec_digit(&r, idx);
      if (nb == (int)sizeof buf) {
        emit(o, buf, (size_t)nb);
        nb = 0;
      }
    }

    emit(o, buf, (size_t)nb);
  }

  emit(o, expbuf, (size_t)explen);
  if (flags & F_MINUS)
    emit_fill(o, ' ', sp);
}

/* %a and %A: normalized, with a leading digit of 1 (0 for zero), as in the BSD libc. For an 80-bit long double the
   BSD libc does not shift the mantissa: the digit before the point is its top nibble (8 to f) and the exponent is
   3 less, as in 0xcp-2 for 3.0L. */
static void fmt_hex(struct out* o, const struct fpv* v, char conv, int width, int prec, int flags) {
  int upper = conv == 'A';
  const char* dg = upper ? "0123456789ABCDEF" : "0123456789abcdef";
  const char* sign;
  unsigned long long m = v->m, frac = 0;
  int lead = 0, e2 = 0, nd, i, explen = 0, ae, maxd = v->x87 ? 15 : 16;
  char hex[20], expb[8];
  long len, sp, zeros = 0;

  if (v->cls) {
    emit_special(o, v, upper, width, flags);
    return;
  }

  sign = fp_sign(v->neg, flags);

  if (m) {
    int sh = __builtin_clzll(m);

    m <<= sh;
    e2 = v->e + 63 - sh;
    if (v->x87) {
      lead = (int)(m >> 60);
      frac = m << 4;
      e2 -= 3;
    } else {
      lead = 1;
      frac = m << 1;
    }
  }

  if (prec < 0) {
    nd = maxd;
    while (nd > 0 && ((frac >> (64 - 4 * nd)) & 15) == 0)
      nd--;
  } else {
    nd = prec;

    if (m && prec < maxd) {
      int shift = 64 - 4 * prec, up;
      unsigned long long q = shift == 64 ? 0 : frac >> shift;

      /* Darwin looks at two digits only: round up when the next digit is above 8, or is 8 and the one after it is
         odd. Everything below is ignored, so 0x1.f801p0 with %.1a gives 0x1.fp+0, and an exact tie always rounds
         down. */
      {
        int d = (int)((frac >> (shift - 4)) & 15), d2 = shift >= 8 ? (int)((frac >> (shift - 8)) & 15) : 0;

        up = d > 8 || (d == 8 && (d2 & 1));
      }

      if (up) {
        q++;
        if (shift == 64 || q == (1ULL << (64 - shift))) {
          q = 0;
          lead++;
        }
      }

      /* A carry out of the leading digit of a double gives 0x2p+0, not 0x1p+1; for the 4 bit digit of a long double
         it gives 0x1p+4 more. */
      if (lead == 16)
        lead = 1, e2 += 4;
      frac = shift == 64 ? 0 : q << shift;
    }
  }

  for (i = 0; i < maxd && i < nd; i++)
    hex[i] = dg[(frac >> (60 - 4 * i)) & 15];

  ae = e2 < 0 ? -e2 : e2;
  expb[explen++] = upper ? 'P' : 'p';
  expb[explen++] = e2 < 0 ? '-' : '+';
  {
    char t[8];
    int nt = 0;

    do {
      t[nt++] = (char)('0' + ae % 10);
      ae /= 10;
    } while (ae);

    while (nt)
      expb[explen++] = t[--nt];
  }

  len = (long)strlen(sign) + 2 + 1 + (nd > 0 || (flags & F_ALT) ? 1 : 0) + nd + explen;
  sp = width > len ? width - len : 0;

  if ((flags & F_ZERO) && !(flags & F_MINUS)) {
    zeros = sp;
    sp = 0;
  }

  if (!(flags & F_MINUS))
    emit_fill(o, ' ', sp);
  emit(o, sign, strlen(sign));
  emit(o, upper ? "0X" : "0x", 2);
  emit_fill(o, '0', zeros);
  {
    emit(o, &dg[lead], 1);
  }

  if (nd > 0 || (flags & F_ALT)) {
    const char* rp = mrun_radix(MRUN_CURRENT_LOCALE);

    emit(o, rp, strlen(rp));
  }
  emit(o, hex, (size_t)(nd < maxd ? nd : maxd));
  emit_fill(o, '0', nd - maxd);
  emit(o, expb, (size_t)explen);
  if (flags & F_MINUS)
    emit_fill(o, ' ', sp);
}

/* ---- conversions ---- */

enum { A_NONE, A_INT, A_LONG, A_LLONG, A_PTR, A_DBL, A_LDBL };

union arg {
  int i;
  long l;
  long long ll;
  void* p;
  double d;
  long double ld;
};

#define NARG 32

struct fmtctx {
  int positional;
  int types[NARG + 1];
  union arg vals[NARG + 1];
  int maxpos;
};

/* The padding of a string, a character or an unknown conversion: Darwin pads with zeros under the 0 flag. */
static char padch(int flags) {
  return (flags & F_ZERO) && !(flags & F_MINUS) ? '0' : ' ';
}

/* The encoding of the current locale (libc/locale/multibyte.c): a byte for 0 to 255 in the C locale, UTF-8 in a UTF-8 locale.
   -1 for a value that has none. */
extern size_t wcrtomb(char*, int, void*);

static int utf8_encode(unsigned c, char* b) {
  size_t k = wcrtomb(b, (int)c, 0);

  return k == (size_t)-1 ? -1 : (int)k;
}

/* %s of the wide functions: a multibyte string in the encoding of the locale, or a wide string. 0, or -1 for a byte
   sequence that is not valid. */
static int wide_string(struct out* o, const void* p, int is_wide, int width, int prec, int flags) {
  const int* w = p;
  const char* s = p;
  long n = 0, i;
  size_t k;
  int c;
  long long state[2] = {0, 0};

  while (prec < 0 || n < prec) {
    if (is_wide) {
      if (!w[n])
        break;
    } else {
      k = mbrtowc(&c, s, 4, state);
      if (!k)
        break;
      if (k > 4)
        return -1;
      s += k;
    }
    n++;
  }

  if (!(flags & F_MINUS))
    emit_fill(o, padch(flags), width - n);

  if (is_wide) {
    emit_wide(o, w, (size_t)n);
  } else {
    for (s = p, i = 0; i < n; i++) {
      s += mbrtowc(&c, s, 4, state);
      emit_wide(o, &c, 1);
    }
  }

  if (flags & F_MINUS)
    emit_fill(o, ' ', width - n);
  return 0;
}

struct spec {
  int flags, width, prec, len; /* len: -2 hh, -1 h, 0, 1 l, 2 ll, 3 L */
  int wpos, ppos, apos;        /* argument numbers of * width, * precision and the value (0: next) */
  int wstar, pstar;
  char conv;
};

static int parse_num(const char** pf) {
  const char* f = *pf;
  int n = 0;

  while (*f >= '0' && *f <= '9') {
    if (n < 100000000)
      n = n * 10 + (*f - '0');
    f++;
  }

  *pf = f;
  return n;
}

/* After '%'. Returns 0 at the end of the string inside a conversion. */
static int parse_spec(const char** pf, struct spec* s) {
  const char* f = *pf;
  const char* q;

  memset(s, 0, sizeof *s);
  s->prec = -1;
  s->width = 0;

  q = f;
  if (*q >= '1' && *q <= '9') {
    int n = parse_num(&q);

    if (*q == '$') {
      s->apos = n;
      f = q + 1;
    }
  }

  for (;; f++) {
    if (*f == '-')
      s->flags |= F_MINUS;
    else if (*f == '+')
      s->flags |= F_PLUS;
    else if (*f == ' ')
      s->flags |= F_SPACE;
    else if (*f == '#')
      s->flags |= F_ALT;
    else if (*f == '0')
      s->flags |= F_ZERO;
    else if (*f == '\'')
      s->flags |= F_GROUP;
    else
      break;
  }

  if (*f == '*') {
    f++;
    s->wstar = 1;
    q = f;
    if (*q >= '1' && *q <= '9') {
      int n = parse_num(&q);

      if (*q == '$') {
        s->wpos = n;
        f = q + 1;
      }
    }
  } else {
    s->width = parse_num(&f);
  }

  if (*f == '.') {
    f++;
    s->prec = 0;

    if (*f == '*') {
      f++;
      s->pstar = 1;
      q = f;
      if (*q >= '1' && *q <= '9') {
        int n = parse_num(&q);

        if (*q == '$') {
          s->ppos = n;
          f = q + 1;
        }
      }
    } else {
      s->prec = parse_num(&f);
    }
  }

  for (;; f++) {
    if (*f == 'l')
      s->len = s->len == 1 ? 2 : 1;
    else if (*f == 'h')
      s->len = s->len == -1 ? -2 : -1;
    else if (*f == 'z' || *f == 't')
      s->len = 1;
    else if (*f == 'j' || *f == 'q')
      s->len = 2;
    else if (*f == 'L')
      s->len = 3;
    else
      break;
  }

  s->conv = *f;
  if (!*f) {
    *pf = f;
    return 0;
  }

  *pf = f + 1;
  return 1;
}

static int arg_type(const struct spec* s) {
  switch (s->conv) {
    case 'd':
    case 'i':
    case 'u':
    case 'x':
    case 'X':
    case 'o':
      return s->len >= 2 ? A_LLONG : s->len == 1 ? A_LONG : A_INT;
    case 'D':
    case 'U':
    case 'O':
      return A_LONG;
    case 'c':
      return A_INT;
    case 'C':
      return A_INT;
    case 's':
    case 'S':
    case 'p':
    case 'n':
      return A_PTR;
    case 'f':
    case 'F':
    case 'e':
    case 'E':
    case 'g':
    case 'G':
    case 'a':
    case 'A':
      return s->len == 3 ? A_LDBL : A_DBL;
  }

  return A_NONE;
}

/* Positional formats: records the type of every argument number, then reads all arguments in order. */
static int scan_positions(struct fmtctx* c, const char* f, va_list ap) {
  int i;

  for (; *f; f++) {
    struct spec s;

    if (*f != '%')
      continue;
    f++;
    if (*f == '%')
      continue;
    if (!parse_spec(&f, &s))
      break;
    f--;
    if (s.wstar && s.wpos > 0 && s.wpos <= NARG)
      c->types[s.wpos] = A_INT;
    if (s.pstar && s.ppos > 0 && s.ppos <= NARG)
      c->types[s.ppos] = A_INT;
    if (s.apos > 0 && s.apos <= NARG) {
      c->types[s.apos] = arg_type(&s);
      if (s.apos > c->maxpos)
        c->maxpos = s.apos;
    }
    if (s.wpos > c->maxpos)
      c->maxpos = s.wpos <= NARG ? s.wpos : NARG;
    if (s.ppos > c->maxpos)
      c->maxpos = s.ppos <= NARG ? s.ppos : NARG;
  }

  for (i = 1; i <= c->maxpos; i++) {
    switch (c->types[i]) {
      case A_LONG:
        c->vals[i].l = va_arg(ap, long);
        break;
      case A_LLONG:
        c->vals[i].ll = va_arg(ap, long long);
        break;
      case A_PTR:
        c->vals[i].p = va_arg(ap, void*);
        break;
      case A_DBL:
        c->vals[i].d = va_arg(ap, double);
        break;
      case A_LDBL:
        c->vals[i].ld = va_arg(ap, long double);
        break;
      default:
        c->types[i] = A_INT;
        c->vals[i].i = va_arg(ap, int);
    }
  }

  return 1;
}

static int has_positions(const char* f) {
  for (; *f; f++) {
    struct spec s;

    if (*f != '%')
      continue;
    f++;
    if (*f == '%')
      continue;
    if (!parse_spec(&f, &s))
      break;
    f--;
    if (s.apos)
      return 1;
    return 0;
  }

  return 0;
}

static int format(struct out* out, const char* f, va_list ap) {
  struct out o = *out;
  struct fmtctx* fc = 0;
  struct fmtctx fcs;

  if (has_positions(f)) {
    memset(&fcs, 0, sizeof fcs);
    fcs.positional = 1;
    scan_positions(&fcs, f, ap);
    fc = &fcs;
  }

  while (*f) {
    const char* lit = f;
    struct spec s;
    int width, prec, flags;
    char c;

    while (*f && *f != '%')
      f++;
    emit(&o, "", 0);
    o.lit = lit;
    o.litn = (size_t)(f - lit);
    if (!*f)
      break;
    f++;

    if (*f == '%') {
      emit(&o, "%", 1);
      f++;
      continue;
    }

    if (!parse_spec(&f, &s))
      break;
    c = s.conv;
    flags = s.flags;
    width = s.width;
    prec = s.prec;

    if (s.wstar) {
      width = fc ? (s.wpos > 0 && s.wpos <= NARG ? fc->vals[s.wpos].i : 0) : va_arg(ap, int);
      if (width < 0) {
        flags |= F_MINUS;
        width = -width;
      }
    }

    if (s.pstar) {
      prec = fc ? (s.ppos > 0 && s.ppos <= NARG ? fc->vals[s.ppos].i : 0) : va_arg(ap, int);
      if (prec < 0)
        prec = -1;
    }

#define ARG(field, type, atype) \
  (fc ? (s.apos > 0 && s.apos <= NARG ? fc->vals[s.apos].field : (type)0) : (type)va_arg(ap, atype))

    switch (c) {
      case 'c':
      case 'C': {
        char b[4];
        int n = 1;

        if (o.wf) {
          int w = ARG(i, int, int);

          if (c == 'c' && s.len != 1)
            w = btowc((unsigned char)w);
          if (!(flags & F_MINUS))
            emit_fill(&o, padch(flags), width - 1);
          emit_wide(&o, &w, 1);
          if (flags & F_MINUS)
            emit_fill(&o, ' ', width - 1);
          break;
        }

        if (c == 'C' || s.len == 1) {
          n = utf8_encode((unsigned)ARG(i, int, int), b);
          if (n < 0) {
            o.err = EILSEQ;
            goto done;
          }
        } else {
          b[0] = (char)ARG(i, int, int);
        }

        if (!(flags & F_MINUS))
          emit_fill(&o, padch(flags), width - n);
        emit(&o, b, (size_t)n);
        if (flags & F_MINUS)
          emit_fill(&o, ' ', width - n);
      } break;

      case 's':
      case 'S': {
        const char* str = (const char*)ARG(p, void*, void*);
        int is_wide = c == 'S' || s.len == 1;
        char tmp[4];
        long n = 0;

        if (!str) {
          str = "(null)";
          is_wide = 0;
        }

        if (o.wf) {
          if (wide_string(&o, str, is_wide, width, prec, flags)) {
            o.err = EILSEQ;
            goto done;
          }
          break;
        }

        if (is_wide) {
          const int* w = (const int*)str;
          long total = 0;
          int i;

          /* The width needs the encoded length, so encode twice: once to measure, once to write. */
          for (i = 0; w[i]; i++) {
            int k = utf8_encode((unsigned)w[i], tmp);

            if (k < 0) {
              o.err = EILSEQ;
              goto done;
            }
            if (prec >= 0 && total + k > prec)
              break;
            total += k;
          }

          if (!(flags & F_MINUS))
            emit_fill(&o, padch(flags), width - total);

          for (i = 0, n = 0; n < total; i++) {
            int k = utf8_encode((unsigned)w[i], tmp);

            emit(&o, tmp, (size_t)k);
            n += k;
          }

          if (flags & F_MINUS)
            emit_fill(&o, ' ', width - total);
          break;
        }

        if (prec >= 0) {
          while (n < prec && str[n])
            n++;
        } else {
          n = (long)strlen(str);
        }

        if (!(flags & F_MINUS))
          emit_fill(&o, padch(flags), width - n);
        emit(&o, str, (size_t)n);
        if (flags & F_MINUS)
          emit_fill(&o, ' ', width - n);
      } break;

      case 'd':
      case 'i':
      case 'D': {
        long long v;
        unsigned long long u;
        char nb[24];
        int n;
        const char* sign;

        if (c == 'D' || s.len == 1)
          v = ARG(l, long, long);
        else if (s.len >= 2)
          v = ARG(ll, long long, long long);
        else {
          v = ARG(i, int, int);
          if (s.len == -1)
            v = (short)v;
          else if (s.len <= -2)
            v = (signed char)v;
        }

        u = v < 0 ? 0 - (unsigned long long)v : (unsigned long long)v;
        sign = fp_sign(v < 0, flags);
        n = utoa_(nb + sizeof nb, u, 10, 0);
        if (prec == 0 && v == 0)
          n = 0;
        emit_num(&o, sign, "", nb + sizeof nb - n, n, width, prec, flags);
      } break;

      case 'u':
      case 'U':
      case 'x':
      case 'X':
      case 'o':
      case 'O': {
        unsigned long long u;
        char nb[24];
        int n, base = (c == 'o' || c == 'O') ? 8 : (c == 'u' || c == 'U') ? 10 : 16;
        const char* prefix = "";

        if (c == 'U' || c == 'O' || s.len == 1)
          u = (unsigned long)ARG(l, long, long);
        else if (s.len >= 2)
          u = (unsigned long long)ARG(ll, long long, long long);
        else {
          u = (unsigned)ARG(i, int, int);
          if (s.len == -1)
            u = (unsigned short)u;
          else if (s.len <= -2)
            u = (unsigned char)u;
        }

        n = utoa_(nb + sizeof nb, u, base, c == 'X');
        if (prec == 0 && u == 0)
          n = 0;
        if ((flags & F_ALT) && u && base == 16)
          prefix = c == 'x' ? "0x" : "0X";
        /* '#' with o makes the first digit a zero; it counts as a digit for the zero padding. */
        if ((flags & F_ALT) && base == 8 && prec <= n && (n == 0 || nb[sizeof nb - n] != '0'))
          nb[sizeof nb - ++n] = '0';

        if (base == 16)
          flags &= ~F_GROUP;
        emit_num(&o, "", prefix, nb + sizeof nb - n, n, width, prec, flags);
      } break;

      case 'p': {
        unsigned long long u = (uintptr_t)ARG(p, void*, void*);
        char nb[24];
        int n = utoa_(nb + sizeof nb, u, 16, 0);

        if (prec == 0 && u == 0)
          n = 0;
        emit_num(&o, "", "0x", nb + sizeof nb - n, n, width, prec, flags & ~F_GROUP);
      } break;

      case 'f':
      case 'F':
      case 'e':
      case 'E':
      case 'g':
      case 'G':
      case 'a':
      case 'A': {
        struct fpv v;

        if (s.len == 3)
          fpv_ldouble(&v, ARG(ld, long double, long double));
        else
          fpv_double(&v, ARG(d, double, double));

        if (c == 'a' || c == 'A')
          fmt_hex(&o, &v, c, width, prec, flags);
        else
          fmt_decimal(&o, &v, c, width, prec, flags);
      } break;

      case 'n': {
        void* p = ARG(p, void*, void*);

        emit(&o, "", 0); /* %n counts the literal text before it */

        if (p) {
          if (s.len == -2)
            *(signed char*)p = (signed char)o.n;
          else if (s.len == -1)
            *(short*)p = (short)o.n;
          else if (s.len == 1)
            *(long*)p = (long)o.n;
          else if (s.len == 2)
            *(long long*)p = (long long)o.n;
          else
            *(int*)p = (int)o.n;
        }
      } break;

      default:
        /* Any other character is printed as it is, padded to the width (BSD libc; glibc prints the '%' too). */
        if (!(flags & F_MINUS))
          emit_fill(&o, padch(flags), width - 1);
        if (o.wf)
          emit_wide(&o, &o.wf[f - 1 - o.f0], 1);
        else
          emit(&o, &c, 1);
        if (flags & F_MINUS)
          emit_fill(&o, ' ', width - 1);
    }
  }

done:
  if (o.err) {
    /* Darwin discards the text before the failing conversion that it has not written yet */
    errno = o.err;
    return -1;
  }

  emit(&o, "", 0);

  return (int)o.n;
}

int __mrun_vformat(mrun_put_fn put, void* ctx, const char* f, va_list ap) {
  struct out o = {.put = put, .ctx = ctx};

  return format(&o, f, ap);
}

int __mrun_vwformat(mrun_wput_fn wput, void* ctx, const int* wf, va_list ap) {
  struct out o = {.wput = wput, .wf = wf, .ctx = ctx};
  char local[256];
  char* f = mrun_narrow_format(wf, local, sizeof local, 0);
  int r;

  if (!f) {
    errno = ENOMEM;
    return -1;
  }

  o.f0 = f;
  r = format(&o, f, ap);
  if (f != local)
    free(f);
  return r;
}
