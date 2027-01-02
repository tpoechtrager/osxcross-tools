/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* strtod, strtof and strtold with correct rounding: the decimal number is converted exactly with big integers and
   rounded once to the precision of the result (ties to even, with gradual underflow), as Darwin's libc and glibc do
   in the default rounding mode. Hexadecimal floating point, "inf", "infinity" and "nan" are accepted. The decimal
   point is the one of LC_NUMERIC. */
#include <errno.h>
#include <float.h>
#include <stdint.h>
#include <string.h>

#include "mrun-locale.h"

#ifdef __SIZEOF_INT128__
typedef unsigned __int128 uq;
#else
typedef unsigned long long uq;
#endif
#define UQ_BITS ((int)(sizeof(uq) * 8))

#if __LDBL_MANT_DIG__ == 64
#define DIGMAX 11540 /* digits that decide a rounding of 64 bits: those of 2^-16445, then a sticky digit */
#define LIMBS 1800
#else
#define DIGMAX 800 /* the same for 53 bits: 767 digits of 2^-1074 */
#define LIMBS 170
#endif

struct fres {
  int neg;
  int cls; /* 0 finite, 1 infinity, 2 NaN */
  uq m;    /* the value is m * 2^q; zero when m == 0 */
  int q;
  int overflow, inexact;
};

/* ---- big integers: little endian base 2^32, normalized (no zero top limb, except for the value 0 with n == 0) */

static int big_len(const unsigned* a, int n) {
  while (n > 0 && a[n - 1] == 0)
    n--;
  return n;
}

static int big_bits(const unsigned* a, int n) {
  int b = 0;
  unsigned t;

  if (!n)
    return 0;
  for (t = a[n - 1]; t; t >>= 1)
    b++;
  return 32 * (n - 1) + b;
}

static int big_muladd(unsigned* a, int n, unsigned long long mul, unsigned add) {
  unsigned long long carry = add;
  int i;

  for (i = 0; i < n; i++) {
    unsigned long long t = a[i] * mul + carry;
    a[i] = (unsigned)t;
    carry = t >> 32;
  }

  if (carry && n < LIMBS)
    a[n++] = (unsigned)carry;
  return n;
}

static int big_mul_pow10(unsigned* a, int n, int k) {
  static const unsigned p10[10] = {1, 10, 100, 1000, 10000, 100000, 1000000, 10000000, 100000000, 1000000000};

  for (; k >= 9; k -= 9)
    n = big_muladd(a, n, 1000000000u, 0);
  if (k)
    n = big_muladd(a, n, p10[k], 0);
  return n;
}

static int big_shl(unsigned* a, int n, int bits) {
  int ws = bits / 32, bs = bits % 32, i;

  if (!n || !bits)
    return n;
  if (n + ws + 1 > LIMBS)
    return n; /* unreachable for the exponent range that the callers allow */

  if (bs) {
    a[n + ws] = 0;
    for (i = n - 1; i >= 0; i--) {
      a[i + ws + 1] |= a[i] >> (32 - bs);
      a[i + ws] = a[i] << bs;
    }
  } else {
    for (i = n - 1; i >= 0; i--)
      a[i + ws] = a[i];
  }

  for (i = 0; i < ws; i++)
    a[i] = 0;
  return big_len(a, bs ? n + ws + 1 : n + ws);
}

static int big_cmp(const unsigned* a, int na, const unsigned* b, int nb) {
  int i;

  if (na != nb)
    return na < nb ? -1 : 1;
  for (i = na - 1; i >= 0; i--)
    if (a[i] != b[i])
      return a[i] < b[i] ? -1 : 1;
  return 0;
}

static int big_sub(unsigned* a, int na, const unsigned* b, int nb) {
  unsigned long long borrow = 0;
  int i;

  for (i = 0; i < na; i++) {
    unsigned long long t = (unsigned long long)a[i] - (i < nb ? b[i] : 0) - borrow;
    a[i] = (unsigned)t;
    borrow = (t >> 32) & 1;
  }

  return big_len(a, na);
}

static int big_shr1(unsigned* a, int n) {
  int i;

  for (i = 0; i < n; i++)
    a[i] = (a[i] >> 1) | (i + 1 < n ? a[i + 1] << 31 : 0);
  return big_len(a, n);
}

/* ---- rounding ---- */

static int uq_bits(uq v) {
  int b = 0;

  while (v) {
    v >>= 1;
    b++;
  }

  return b;
}

/* Rounds m * 2^q (plus a tail below it if sticky) to p bits with exponents of the lowest bit of at least qmin; the
   largest finite value has a highest bit of weight 2^emax. */
static void round_pack(struct fres* r, uq m, int q, int sticky, int p, int qmin, int emax) {
  int bl = uq_bits(m), s;

  r->overflow = 0;
  r->inexact = sticky;

  if (bl < p && q > qmin && !sticky) {
    int sh = p - bl < q - qmin ? p - bl : q - qmin;

    m <<= sh;
    q -= sh;
    bl += sh;
  }

  s = bl - p;
  if (qmin - q > s)
    s = qmin - q;
  if (s < 0)
    s = 0;

  if (s > 0) {
    if (s > bl) {
      m = 0;
      r->inexact = 1;
    } else {
      uq half = (uq)1 << (s - 1), rem = s >= UQ_BITS ? m : m & ((half << 1) - 1);

      m = s >= UQ_BITS ? 0 : m >> s;
      if (rem || sticky)
        r->inexact = 1;
      if (rem > half || (rem == half && (sticky || (m & 1))))
        m++;
    }

    q += s;
  }

  if (p < UQ_BITS && m == ((uq)1 << p)) {
    m >>= 1;
    q++;
  }

  if (m && q + uq_bits(m) - 1 > emax)
    r->overflow = 1;
  r->m = m;
  r->q = q;
}

/* ---- parsing ---- */

static int is_space(int c) {
  return c == ' ' || (c >= 9 && c <= 13);
}

static int lower(int c) {
  return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

static int hexval(int c) {
  if (c >= '0' && c <= '9')
    return c - '0';
  c = lower(c);
  return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

static int match_word(const char* p, const char* w) {
  int i;

  for (i = 0; w[i]; i++)
    if (lower((unsigned char)p[i]) != w[i])
      return 0;
  return 1;
}

/* An optional exponent: [+-]digits after the letter at *p. Returns the end, or p itself without digits. */
static const char* parse_exp(const char* p, int* out) {
  const char* q = p + 1;
  int neg = 0, v = 0;

  if (*q == '+' || *q == '-')
    neg = *q++ == '-';
  if (*q < '0' || *q > '9')
    return p;

  for (; *q >= '0' && *q <= '9'; q++)
    if (v < 100000)
      v = v * 10 + (*q - '0');

  *out = neg ? -v : v;
  return q;
}

/* pt_hi: a decimal exponent above which the value overflows, pt_lo: below which it is zero (both are bounds that
   are safe; values near them take the exact path). */
static const char* convert_(const char* s, const char* rp, int p, int qmin, int emax, int pt_hi, int pt_lo, struct fres* r) {
  const char* t = s;
  size_t rl = strlen(rp);
  int neg = 0;

  memset(r, 0, sizeof *r);
  while (is_space((unsigned char)*t))
    t++;
  if (*t == '+' || *t == '-')
    neg = *t++ == '-';
  r->neg = neg;

  if (match_word(t, "inf")) {
    r->cls = 1;
    return match_word(t, "infinity") ? t + 8 : t + 3;
  }

  if (match_word(t, "nan")) {
    r->cls = 2;
    t += 3;

    if (*t == '(') {
      const char* u = t + 1;

      while (*u && *u != ')') /* Darwin accepts any characters, "nan(a b)" is 8 long; glibc only alphanumerics */
        u++;
      if (*u == ')')
        t = u + 1;
    }

    return t;
  }

  if (t[0] == '0' && lower((unsigned char)t[1]) == 'x' &&
      (hexval((unsigned char)t[2]) >= 0 || (!strncmp(t + 2, rp, rl) && hexval((unsigned char)t[2 + rl]) >= 0))) {
    unsigned long long m = 0;
    int bexp = 0, pexp = 0, sticky = 0, seen_point = 0, sh;

    for (t += 2;; t++) {
      int d;

      if (!seen_point && !strncmp(t, rp, rl)) {
        seen_point = 1;
        t += rl - 1;
        continue;
      }

      d = hexval((unsigned char)*t);
      if (d < 0)
        break;

      /* Take as many bits of the digit as fit into 64; the rest only matters as a sticky bit. */
      {
        int free_bits = m ? __builtin_clzll(m) : 64, take = free_bits < 4 ? free_bits : 4, dropped = 4 - take;

        m = take ? m << take | (unsigned)(d >> dropped) : m;
        if (d & ((1 << dropped) - 1))
          sticky = 1;
        bexp += dropped;
        if (seen_point)
          bexp -= 4;
      }
    }

    if (lower((unsigned char)*t) == 'p')
      t = parse_exp(t, &pexp);
    if (!m)
      return t;

    sh = __builtin_clzll(m);
    m <<= sh;
    round_pack(r, m, bexp - sh + pexp, sticky, p, qmin, emax);
    return t;
  }

  /* decimal */
  {
    char dig[DIGMAX + 2];
    int nd = 0, exp10 = 0, seen_point = 0, any = 0, sticky = 0, i, e = 0;
    unsigned a[LIMBS], dn[LIMBS], tt[LIMBS];
    int na, nb, ntt, q, bn, bd;
    uq qm = 0;
    int pt10;

    for (;; t++) {
      if (!seen_point && !strncmp(t, rp, rl)) {
        seen_point = 1;
        t += rl - 1;
        continue;
      }

      if (*t < '0' || *t > '9')
        break;
      any = 1;

      if (nd == 0 && *t == '0') {
        if (seen_point)
          exp10--;
        continue;
      }

      if (nd < DIGMAX) {
        dig[nd++] = *t;
        if (seen_point)
          exp10--;
      } else {
        if (*t != '0')
          sticky = 1;
        if (!seen_point)
          exp10++;
      }
    }

    if (!any)
      return s;
    if (*t == 'e' || *t == 'E')
      t = parse_exp(t, &e);

    exp10 += e;
    while (nd > 0 && dig[nd - 1] == '0') {
      nd--;
      exp10++;
    }

    if (!nd)
      return t;

    if (sticky) {
      dig[nd++] = '1';
      exp10--;
    }

    pt10 = nd + exp10;

    if (pt10 > pt_hi) {
      r->overflow = 1;
      return t;
    }

    if (pt10 < pt_lo) {
      r->inexact = 1;
      return t;
    }

    na = 0;
    for (i = 0; i < nd;) {
      int k = nd - i < 9 ? nd - i : 9, j;
      unsigned long long mul = 1;
      unsigned v = 0;

      for (j = 0; j < k; j++) {
        v = v * 10 + (unsigned)(dig[i + j] - '0');
        mul *= 10;
      }

      if (na == 0) {
        a[0] = v;
        na = v ? 1 : 0;
      } else {
        na = big_muladd(a, na, mul, v);
      }

      i += k;
    }

    dn[0] = 1;
    nb = 1;

    if (exp10 >= 0)
      na = big_mul_pow10(a, na, exp10);
    else
      nb = big_mul_pow10(dn, nb, -exp10);

    bn = big_bits(a, na);
    bd = big_bits(dn, nb);
    q = bn - bd - p - 1;
    /* Two bits below the lowest bit of the result, so that a rounding decision exists for subnormal values. */
    if (q < qmin - 2)
      q = qmin - 2;

    if (q > 0)
      nb = big_shl(dn, nb, q);
    else if (q < 0)
      na = big_shl(a, na, -q);

    memcpy(tt, dn, (size_t)nb * sizeof(unsigned));
    ntt = big_shl(tt, nb, p + 1);

    if (p + 2 > UQ_BITS && q > qmin - 2) {
      /* Without a type of 128 bits (32-bit targets) the quotient of p + 2 bits does not fit uq. The quotient of the
         bits p + 1 to 1 does, with its top bit (bit p of that quotient) apart; the lowest bit and the remainder follow,
         and the rounding is done here. */
      int hi = 0, rbit, sticky;
      uq m;
      int qq = q;

      for (i = p + 1; i >= 1; i--) {
        if (big_cmp(a, na, tt, ntt) >= 0) {
          na = big_sub(a, na, tt, ntt);
          if (i - 1 >= UQ_BITS)
            hi = 1;
          else
            qm |= (uq)1 << (i - 1);
        }

        ntt = big_shr1(tt, ntt);
      }

      i = 0; /* the lowest bit of the quotient */
      if (big_cmp(a, na, tt, ntt) >= 0) {
        na = big_sub(a, na, tt, ntt);
        i = 1;
      }

      sticky = na != 0;
      if (hi) { /* 66 bits: two bits go */
        m = qm >> 1 | (uq)1 << (UQ_BITS - 1);
        rbit = (int)(qm & 1);
        sticky |= i;
        qq += 2;
      } else { /* 65 bits: one bit goes */
        m = qm;
        rbit = i;
        qq += 1;
      }

      r->overflow = 0;
      r->inexact = rbit || sticky;
      if (rbit && (sticky || (m & 1))) {
        m++;
        if (!m) {
          m = (uq)1 << (UQ_BITS - 1);
          qq++;
        }
      }

      if (m && qq + uq_bits(m) - 1 > emax)
        r->overflow = 1;
      r->m = m;
      r->q = qq;
      return t;
    }

    for (i = p + 1; i >= 0; i--) {
      if (big_cmp(a, na, tt, ntt) >= 0) {
        na = big_sub(a, na, tt, ntt);
        if (i < UQ_BITS)
          qm |= (uq)1 << i;
      }

      ntt = big_shr1(tt, ntt);
    }

    round_pack(r, qm, q, na != 0, p, qmin, emax);
  }

  return t;
}

static const char* convert(const char* s, void* loc, int p, int qmin, int emax, int pt_hi, int pt_lo, struct fres* r) {
  const char* end = convert_(s, mrun_radix(loc), p, qmin, emax, pt_hi, pt_lo, r);

  /* No number: the result is a positive zero, whatever sign was read. */
  if (end == s)
    memset(r, 0, sizeof *r);
  return end;
}

/* ---- the results ---- */

static void set_errno(const struct fres* r, int p) {
  if (r->overflow)
    errno = ERANGE;
  else if (r->inexact && (r->m >> (p - 1)) == 0)
    errno = ERANGE; /* zero or a subnormal that lost bits */
}

/* 1 if a double operation rounds once, to nearest, and raises no signal for an inexact result. */
static inline int plain_rounding(void) {
#if FLT_EVAL_METHOD == 0 && (defined(__x86_64__) || defined(__i386__))
  return (__builtin_ia32_stmxcsr() & 0x7000) == 0x1000; /* rounding control, mask of the inexact exception */
#elif FLT_EVAL_METHOD == 0 && defined(__arm64__)
  return (__builtin_arm_rsr64("fpcr") & 0xc01000) == 0; /* RMode, IXE */
#else
  return 0;
#endif
}

/* Decimal numbers of at most 19 digits without an exponent whose digits, read as an integer, are below 2^53. That
   integer and the power of ten below it are exact in a double, so their quotient is rounded once and correctly. An
   inexact quotient sets the inexact flag, which convert does not do; so does strtold where long double is a double.
   Returns the end of the number, 0 if convert has to read it. */
static const char* short_decimal(const char* s, void* loc, double* d) {
  static const double pow10[] = {1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,  1e8,  1e9,
                                 1e10, 1e11, 1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19};
  const char* radix = mrun_radix(loc);
  unsigned long long m = 0;
  int neg = 0, digits = 0, frac = 0, point = 0;

  if (radix[0] != '.' || radix[1])
    return 0;
  if (*s == '-' || *s == '+')
    neg = *s++ == '-';
  if (*s == '0' && (s[1] == 'x' || s[1] == 'X'))
    return 0;

  for (;; s++) {
    if (*s >= '0' && *s <= '9') {
      if (++digits > 19)
        return 0;
      m = m * 10 + (unsigned)(*s - '0');
      frac += point;
    } else if (*s == '.' && !point) {
      point = 1;
    } else {
      break;
    }
  }

  if (!digits || m >> 53 || *s == 'e' || *s == 'E' || !plain_rounding())
    return 0;
  *d = (double)(long long)m / pow10[frac];
  if (neg)
    *d = -*d;
  return s;
}

static double strtod_x(const char* s, char** e, void* loc) {
  struct fres r;
  const char* end;
  unsigned long long bits;
  double d;

  if ((end = short_decimal(s, loc, &d))) {
    if (e)
      *e = (char*)end;
    return d;
  }

  end = convert(s, loc, 53, -1074, 1023, 310, -330, &r);
  if (e)
    *e = (char*)end;

  if (r.cls == 1 || r.overflow) {
    bits = 0x7ffULL << 52;
    if (r.overflow)
      errno = ERANGE;
  } else if (r.cls == 2) {
    bits = 0x7ffULL << 52 | 1ULL << 51;
  } else {
    unsigned long long m = (unsigned long long)r.m;

    set_errno(&r, 53);
    if (m >> 52)
      bits = (unsigned long long)(r.q + 52 + 1023) << 52 | (m & ((1ULL << 52) - 1));
    else
      bits = m;
  }

  bits |= (unsigned long long)r.neg << 63;
  memcpy(&d, &bits, sizeof d);
  return d;
}

static float strtof_x(const char* s, char** e, void* loc) {
  struct fres r;
  const char* end = convert(s, loc, 24, -149, 127, 40, -60, &r);
  unsigned bits;
  float f;

  if (e)
    *e = (char*)end;

  if (r.cls == 1 || r.overflow) {
    bits = 0xffu << 23;
    if (r.overflow)
      errno = ERANGE;
  } else if (r.cls == 2) {
    bits = 0xffu << 23 | 1u << 22;
  } else {
    unsigned m = (unsigned)r.m;

    set_errno(&r, 24);
    if (m >> 23)
      bits = (unsigned)(r.q + 23 + 127) << 23 | (m & ((1u << 23) - 1));
    else
      bits = m;
  }

  bits |= (unsigned)r.neg << 31;
  memcpy(&f, &bits, sizeof f);
  return f;
}

#if __LDBL_MANT_DIG__ == 64
static long double strtold_x(const char* s, char** e, void* loc) {
  struct fres r;
  const char* end = convert(s, loc, 64, -16445, 16383, 4934, -4960, &r);
  unsigned long long m = 0;
  unsigned short se;
  long double d;

  if (e)
    *e = (char*)end;

  if (r.cls == 1 || r.overflow) {
    m = 1ULL << 63;
    se = 0x7fff;
    if (r.overflow)
      errno = ERANGE;
  } else if (r.cls == 2) {
    m = 3ULL << 62;
    se = 0x7fff;
  } else {
    m = (unsigned long long)r.m;
    set_errno(&r, 64);
    se = m >> 63 ? (unsigned short)(r.q + 63 + 16383) : 0;
  }

  se |= (unsigned short)(r.neg << 15);
  memset(&d, 0, sizeof d);
  memcpy(&d, &m, 8);
  memcpy((char*)&d + 8, &se, 2);
  return d;
}
#else
static long double strtold_x(const char* s, char** e, void* loc) {
  return strtod_x(s, e, loc);
}
#endif

double strtod(const char* s, char** e) {
  return strtod_x(s, e, MRUN_CURRENT_LOCALE);
}

float strtof(const char* s, char** e) {
  return strtof_x(s, e, MRUN_CURRENT_LOCALE);
}

long double strtold(const char* s, char** e) {
  return strtold_x(s, e, MRUN_CURRENT_LOCALE);
}

double strtod_l(const char* s, char** e, void* l) {
  return strtod_x(s, e, l);
}

float strtof_l(const char* s, char** e, void* l) {
  return strtof_x(s, e, l);
}

long double strtold_l(const char* s, char** e, void* l) {
  return strtold_x(s, e, l);
}
