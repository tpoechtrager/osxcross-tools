/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The libm functions of Darwin that musl does not have under these names: classification, the
   reentrant lgamma functions, sinpi and its relatives, sincos. */
#include <float.h>
#include <math.h>

#undef isinf
#undef isnan

/* An asm label is the symbol name as it is, with its leading underscore. */
#define SYM(name) __asm__(name)

int __math_errhandling(void) {
  return MATH_ERREXCEPT;
}

#define CLASSIFY(sfx, T, MIN)                                                                      \
  int __fpclassify##sfx(T x) {                                                                     \
    if (__builtin_isnan(x))                                                                        \
      return FP_NAN;                                                                               \
    if (__builtin_isinf(x))                                                                        \
      return FP_INFINITE;                                                                          \
    if (x == 0)                                                                                    \
      return FP_ZERO;                                                                              \
    return __builtin_fabs(x) < MIN ? FP_SUBNORMAL : FP_NORMAL;                                     \
  }                                                                                                \
  int __isnormal##sfx(T x) {                                                                       \
    return __builtin_isnormal(x);                                                                  \
  }                                                                                                \
  int __isfinite##sfx(T x) {                                                                       \
    return __builtin_isfinite(x);                                                                  \
  }                                                                                                \
  int __isinf##sfx(T x) {                                                                          \
    return __builtin_isinf(x);                                                                     \
  }                                                                                                \
  int __isnan##sfx(T x) {                                                                          \
    return __builtin_isnan(x);                                                                     \
  }                                                                                                \
  int __signbit##sfx(T x) {                                                                        \
    return __builtin_signbit(x);                                                                   \
  }

CLASSIFY(f, float, FLT_MIN)
CLASSIFY(d, double, DBL_MIN)
CLASSIFY(l, long double, LDBL_MIN)

#if defined(__arm__) && !defined(__fpclassifyd)
/* The name of __fpclassifyd for programs built with the headers of iOS before 6.0, which math.h maps with a macro. */
int libm_fpclassify(double x) SYM("___fpclassify");

int libm_fpclassify(double x) {
  return __fpclassifyd(x);
}
#endif

int isinf(double x) {
  return __builtin_isinf(x);
}

int isnan(double x) {
  return __builtin_isnan(x);
}

/* musl's functions, which share the code with lgamma. */
double __lgamma_r(double, int*);
float __lgammaf_r(float, int*);
long double __lgammal_r(long double, int*);

double lgamma_r(double x, int* sign) {
  return __lgamma_r(x, sign);
}

float lgammaf_r(float x, int* sign) {
  return __lgammaf_r(x, sign);
}

long double lgammal_r(long double x, int* sign) {
  return __lgammal_r(x, sign);
}

/* math.h declares the struct types, and defines __sincos and its relatives as inline functions on top of the
   _stret functions (older deployment targets: of sin and cos). The out of line versions, which programs built
   with other headers import, are defined here under their symbol names. */
struct pair_d {
  double s, c;
};

struct pair_f {
  float s, c;
};

/* An asm label is the symbol name as it is, with its leading underscore. */
struct pair_d libm_sincos_stret(double) SYM("___sincos_stret");
struct pair_f libm_sincosf_stret(float) SYM("___sincosf_stret");
struct pair_d libm_sincospi_stret(double) SYM("___sincospi_stret");
struct pair_f libm_sincospif_stret(float) SYM("___sincospif_stret");
void libm_sincos(double, double*, double*) SYM("___sincos");
void libm_sincosf(float, float*, float*) SYM("___sincosf");
void libm_sincospi(double, double*, double*) SYM("___sincospi");
void libm_sincospif(float, float*, float*) SYM("___sincospif");

void libm_sincos(double x, double* s, double* c) {
  *s = sin(x);
  *c = cos(x);
}

void libm_sincosf(float x, float* s, float* c) {
  *s = sinf(x);
  *c = cosf(x);
}

/* Clang calls these for a sin and a cos of the same argument. */
struct pair_d libm_sincos_stret(double x) {
  struct pair_d r = {sin(x), cos(x)};
  return r;
}

struct pair_f libm_sincosf_stret(float x) {
  struct pair_f r = {sinf(x), cosf(x)};
  return r;
}

/* 10**x as 2**(x * log2(10)), with the product as a sum of two doubles. Exact for the integers up to 22. */
double __exp10(double x) {
  static const double lg_hi = 0x1.a934f0979a371p+1, lg_lo = 0x1.7f2495fb7fa6dp-53, ln2 = 0.6931471805599453;
  static const double p10[] = {1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,  1e8,  1e9,  1e10, 1e11,
                               1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22};
  double h, l, r;

  if (x == floor(x) && fabs(x) <= 22)
    return x < 0 ? 1 / p10[(int)-x] : p10[(int)x];
  if (!isfinite(x) || fabs(x) > 400)
    return exp2(x * 4);
  h = x * lg_hi;
  l = fma(x, lg_hi, -h) + x * lg_lo;
  r = exp2(h);
  if (!isfinite(r) || r == 0)
    return r;
  return r + r * l * ln2;
}

float __exp10f(float x) {
  return (float)__exp10(x);
}

/* sin(pi * x) and cos(pi * x) for 0 <= x <= 1/4, with pi as a sum of two doubles. */
static const double pi_hi = 3.141592653589793116, pi_lo = 1.224646799147353207e-16;

static double sin_pi_quarter(double x) {
  double h = pi_hi * x, l = fma(pi_hi, x, -h) + pi_lo * x;
  return sin(h) + l * cos(h);
}

static double cos_pi_quarter(double x) {
  double h = pi_hi * x, l = fma(pi_hi, x, -h) + pi_lo * x;
  return cos(h) - l * sin(h);
}

/* sin(pi * r) and cos(pi * r) for 0 <= r <= 1/2. */
static double sin_pi_half(double r) {
  return r <= 0.25 ? sin_pi_quarter(r) : cos_pi_quarter(0.5 - r);
}

static double cos_pi_half(double r) {
  return r <= 0.25 ? cos_pi_quarter(r) : sin_pi_quarter(0.5 - r);
}

double __sinpi(double x) {
  double a = fabs(x), r;
  int neg = signbit(x);

  if (!isfinite(x))
    return x - x;
  if (a >= 0x1p52)
    return copysign(0.0, x);
  if (a < 0x1p-60)
    return a < 0x1p-900 ? x * pi_hi : x * pi_hi + x * pi_lo;
  r = fmod(a, 2.0);
  if (r > 1) {
    r -= 1;
    neg = !neg;
  }
  if (r > 0.5)
    r = 1 - r;
  r = sin_pi_half(r);
  return neg ? -r : r;
}

double __cospi(double x) {
  double r = fmod(fabs(x), 2.0);
  int neg = 0;

  if (!isfinite(x))
    return x - x;
  if (fabs(x) < 0x1p-30)
    return 1 - 0x1p-60;
  if (r > 1)
    r = 2 - r;
  if (r > 0.5) {
    r = 1 - r;
    neg = 1;
  }
  r = cos_pi_half(r);
  return neg ? -r : r;
}

/* tanpi as IEEE 754-2019 and glibc define it at the integers and the poles. For x > 0 it is +0 at even and -0 at
   odd integers, and +inf at n + 1/2 for even n, -inf for odd n. tanpi is odd. */
double __tanpi(double x) {
  double a = fabs(x), n, r, t;

  if (!isfinite(x))
    return x - x;
  if (a == 0)
    return x;
  n = floor(a);
  r = a - n;
  if (r == 0 || a >= 0x1p52) {
    t = fmod(a, 2.0) == 0 ? 0.0 : -0.0;
    return x < 0 ? -t : t;
  }
  if (r == 0.5) {
    volatile double zero = 0;
    t = (fmod(n, 2.0) == 0 ? 1 : -1) / zero;
  } else {
    int flip = r > 0.5;
    if (flip)
      r = 1 - r;
    if (r < 0x1p-60)
      t = r * pi_hi;
    else if (r <= 0.25)
      t = sin_pi_quarter(r) / cos_pi_quarter(r);
    else
      t = cos_pi_quarter(0.5 - r) / sin_pi_quarter(0.5 - r);
    if (flip)
      t = -t;
  }
  return x < 0 ? -t : t;
}

void libm_sincospi(double x, double* s, double* c) {
  *s = __sinpi(x);
  *c = __cospi(x);
}

float __sinpif(float x) {
  return (float)__sinpi(x);
}

float __cospif(float x) {
  return (float)__cospi(x);
}

float __tanpif(float x) {
  return (float)__tanpi(x);
}

void libm_sincospif(float x, float* s, float* c) {
  *s = __sinpif(x);
  *c = __cospif(x);
}

struct pair_d libm_sincospi_stret(double x) {
  struct pair_d r = {__sinpi(x), __cospi(x)};
  return r;
}

struct pair_f libm_sincospif_stret(float x) {
  struct pair_f r = {__sinpif(x), __cospif(x)};
  return r;
}
