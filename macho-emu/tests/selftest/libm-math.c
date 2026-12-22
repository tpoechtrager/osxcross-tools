/* The <math.h> functions against fixed results of glibc (libm-math-table.h; the big comparison with random inputs
   is not part of this test). Finite results may differ by a number of ulps per function; zeros, infinities and
   NaNs must match in kind and sign (a NaN has any sign). Ends with 0, or the number of failures (at most 100). */
#define _REENTRANT 1 /* lgamma_r */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <limits.h>

#include "libm-math-table.h"

static int failures;

/* math.h declares these out of line functions only for old deployment targets. */
int __isnand(double), __isinfd(double), __isfinited(double), __isnormald(double), __signbitd(double);
int __isnanf(float), __isinff(float), __isfinitef(float), __isnormalf(float), __signbitf(float);
int __isnanl(long double), __isinfl(long double), __isfinitel(long double), __isnormall(long double), __signbitl(long double);
int __fpclassifyd(double), __fpclassifyf(float), __fpclassifyl(long double);

/* math.h hides these below iOS 7 (armv6) */
double __sinpi(double), __cospi(double), __tanpi(double), __exp10(double);
float __sinpif(float), __cospif(float), __tanpif(float), __exp10f(float);

/* The out of line __sincos family, by symbol name: math.h makes inline functions of it, or hides it below iOS 7. */
struct pair_d {
  double s, c;
};
struct pair_f {
  float s, c;
};
void t_sincos(double, double*, double*) __asm__("___sincos");
void t_sincosf(float, float*, float*) __asm__("___sincosf");
void t_sincospi(double, double*, double*) __asm__("___sincospi");
void t_sincospif(float, float*, float*) __asm__("___sincospif");
struct pair_d t_sincos_stret(double) __asm__("___sincos_stret");
struct pair_f t_sincosf_stret(float) __asm__("___sincosf_stret");
struct pair_d t_sincospi_stret(double) __asm__("___sincospi_stret");
struct pair_f t_sincospif_stret(float) __asm__("___sincospif_stret");

static void fail(const char* what, const char* name, uint64_t x, uint64_t y, uint64_t got, uint64_t want) {
  failures++;
  if (failures <= 20)
    fprintf(stderr, "FAIL %s %s(%llx, %llx) = %llx, expected %llx\n", what, name, (unsigned long long)x,
            (unsigned long long)y, (unsigned long long)got, (unsigned long long)want);
}

/* The distance of two finite values of the same sign class in representable numbers. */
static uint64_t ulps64(uint64_t a, uint64_t b) {
  int64_t x = a >> 63 ? INT64_MIN - (int64_t)a : (int64_t)a;
  int64_t y = b >> 63 ? INT64_MIN - (int64_t)b : (int64_t)b;
  return x > y ? (uint64_t)x - (uint64_t)y : (uint64_t)y - (uint64_t)x;
}

static uint64_t bits64(double d) {
  uint64_t u;
  memcpy(&u, &d, 8);
  return u;
}

static uint32_t bits32(float f) {
  uint32_t u;
  memcpy(&u, &f, 4);
  return u;
}

/* kind: 0 finite nonzero, 1 zero, 2 infinity, 3 NaN */
static int kind64(uint64_t u) {
  uint64_t e = u >> 52 & 0x7ff;
  if (e == 0x7ff)
    return u << 12 ? 3 : 2;
  return (u << 1) ? 0 : 1;
}

static int kind32(uint32_t u) {
  uint32_t e = u >> 23 & 0xff;
  if (e == 0xff)
    return u << 9 ? 3 : 2;
  return (u << 1) ? 0 : 1;
}

/* Allowed error in ulps. The functions of the first group are exact; the others are measured in
   libm-math.c's history: musl's algorithms, 1 ulp except where listed. */
static unsigned tol(const char* n) {
  static const char* const exact[] = {"ceil", "floor", "trunc", "round", "rint", "nearbyint", "fabs", "sqrt", "logb", "fmod", "remainder",
                                      "fdim", "fmax", "fmin", "copysign", "nextafter", 0};
  static const char* const two[] = {"sinh", "cosh", "tanh", "asinh", "acosh", "atanh", "expm1", "log1p", "erf", "erfc", "hypot", "atan2",
                                    "cbrt", "__tanpi", "__sinpi", "__cospi", "__exp10", 0};
  static const char* const many[] = {"tgamma", "j0", "j1", "y0", "y1", "lgamma", 0};
  int i;
  for (i = 0; exact[i]; i++)
    if (!strcmp(n, exact[i]))
      return 0;
  for (i = 0; two[i]; i++)
    if (!strcmp(n, two[i]))
      return 2;
  for (i = 0; many[i]; i++)
    if (!strcmp(n, many[i]))
      return 8;
  return 1;
}

#define NAME(f) #f,
#define PTR(f) f,
#define PTRF(f) f##f,
#define PTR2(f) f,
#define PTR2F(f) f##f,

/* The float versions of the Darwin names have the f after the name: __sinpif. */
static float sinpif_(float x) { return __sinpif(x); }
static float cospif_(float x) { return __cospif(x); }
static float tanpif_(float x) { return __tanpif(x); }
static float exp10f_(float x) { return __exp10f(x); }

static const char* const UN[] = {LIBM_UNARY(NAME)};
static const char* const BN[] = {LIBM_BINARY(NAME)};

static double (*const UD[])(double) = {acos, asin, atan, acosh, asinh, atanh, cos, sin, tan, cosh, sinh, tanh, exp, exp2, expm1, log, log10,
                                       log1p, log2, logb, cbrt, erf, erfc, lgamma, tgamma, ceil, floor, trunc, round, rint, nearbyint,
                                       fabs, sqrt, j0, j1, y0, y1, __sinpi, __cospi, __tanpi, __exp10};
static float (*const UF[])(float) = {acosf, asinf, atanf, acoshf, asinhf, atanhf, cosf, sinf, tanf, coshf, sinhf, tanhf, expf, exp2f,
                                     expm1f, logf, log10f, log1pf, log2f, logbf, cbrtf, erff, erfcf, lgammaf, tgammaf, ceilf, floorf,
                                     truncf, roundf, rintf, nearbyintf, fabsf, sqrtf, sinpif_, cospif_, tanpif_, exp10f_};
static double (*const BD[])(double, double) = {atan2, pow, fmod, hypot, remainder, fdim, fmax, fmin, copysign, nextafter};
static float (*const BF[])(float, float) = {atan2f, powf, fmodf, hypotf, remainderf, fdimf, fmaxf, fminf, copysignf, nextafterf};

static int check64(const char* what, const char* name, uint64_t x, uint64_t y, uint64_t got, uint64_t want) {
  int kg = kind64(got), kw = kind64(want);
  if (kg != kw || (kw >= 1 && kw <= 2 && got != want) || (kw == 0 && (got >> 63) != (want >> 63)) ||
      (kw == 0 && ulps64(got, want) > tol(name))) {
    fail(what, name, x, y, got, want);
    return 1;
  }
  return 0;
}

static int check32(const char* what, const char* name, uint32_t x, uint32_t y, uint32_t got, uint32_t want) {
  int kg = kind32(got), kw = kind32(want);
  int64_t a = got >> 31 ? INT32_MIN - (int64_t)(int32_t)got : (int32_t)got;
  int64_t b = want >> 31 ? INT32_MIN - (int64_t)(int32_t)want : (int32_t)want;
  uint64_t d = a > b ? a - b : b - a;
  if (kg != kw || (kw >= 1 && kw <= 2 && got != want) || (kw == 0 && (got >> 31) != (want >> 31)) || (kw == 0 && d > tol(name))) {
    fail(what, name, x, y, got, want);
    return 1;
  }
  return 0;
}

static void table(void) {
  unsigned i;
  uint64_t x64 = 0;
  for (i = 0; i < sizeof D1 / sizeof *D1; i++) {
    double x;
    memcpy(&x, &D1[i].x, 8);
    check64("double", UN[D1[i].fn], D1[i].x, 0, bits64(UD[D1[i].fn](x)), D1[i].r);
  }
  for (i = 0; i < sizeof F1 / sizeof *F1; i++) {
    float x;
    int fn = F1[i].fn;
    memcpy(&x, &F1[i].x, 4);
    /* UN lists the double-only functions j0 .. y1 too; the float table does not. */
    check32("float", UN[fn < 33 ? fn : fn + 4], F1[i].x, 0, bits32(UF[fn](x)), F1[i].r);
  }
  for (i = 0; i < sizeof D2 / sizeof *D2; i++) {
    double x, y;
    memcpy(&x, &D2[i].x, 8);
    memcpy(&y, &D2[i].y, 8);
    check64("double", BN[D2[i].fn], D2[i].x, D2[i].y, bits64(BD[D2[i].fn](x, y)), D2[i].r);
  }
  for (i = 0; i < sizeof F2 / sizeof *F2; i++) {
    float x, y;
    memcpy(&x, &F2[i].x, 4);
    memcpy(&y, &F2[i].y, 4);
    check32("float", BN[F2[i].fn], F2[i].x, F2[i].y, bits32(BF[F2[i].fn](x, y)), F2[i].r);
  }
  (void)x64;
}

/* Results that do not fit the table: integers, pointers, classification. */
#define EXPECT(cond)                                                                               \
  do {                                                                                             \
    if (!(cond)) {                                                                                 \
      failures++;                                                                                  \
      if (failures <= 20)                                                                          \
        fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #cond);                                    \
    }                                                                                              \
  } while (0)

/* a and b are at most n representable numbers apart */
static int close(double a, double b, unsigned n) {
  int64_t x, y;
  uint64_t d;

  memcpy(&x, &a, 8);
  memcpy(&y, &b, 8);
  if (x < 0)
    x = INT64_MIN - x;
  if (y < 0)
    y = INT64_MIN - y;
  d = x > y ? (uint64_t)x - (uint64_t)y : (uint64_t)y - (uint64_t)x;
  return d <= n;
}

static void misc(void) {
  volatile double inf = INFINITY, nn = NAN, z = 0.0, mz = -0.0, big = 1e300, tiny = 4.9e-324;
  volatile float finf = INFINITY, fbig = 3e38f, ftiny = 1.4e-45f;
  int e;
  double ip, r;
  float fip;
  int q;
  int sg;

  EXPECT(math_errhandling == MATH_ERREXCEPT);
  EXPECT(fpclassify(inf) == FP_INFINITE && fpclassify(nn) == FP_NAN && fpclassify(z) == FP_ZERO && fpclassify(tiny) == FP_SUBNORMAL &&
         fpclassify(1.0) == FP_NORMAL);
  EXPECT(fpclassify(finf) == FP_INFINITE && fpclassify(ftiny) == FP_SUBNORMAL && fpclassify(fbig) == FP_NORMAL);
  EXPECT(isnormal(1.0) && !isnormal(tiny) && !isnormal(z) && !isnormal(inf) && isfinite(big) && !isfinite(inf) && !isfinite(nn));
  EXPECT(isinf(inf) && !isinf(nn) && isnan(nn) && !isnan(big) && signbit(mz) && !signbit(z) && signbit(-inf));
  EXPECT(isinf((double)finf) && isnan((float)nn) && signbit(-1.0f));
  EXPECT(isgreater(2.0, 1.0) && isless(1.0, 2.0) && !isless(nn, 1.0) && isunordered(nn, 1.0) && islessgreater(1.0, 2.0));
  /* The out of line versions of the inline functions of math.h. */
  EXPECT(isnan(nn) && __isnand(nn) && __isinfd(inf) && __isfinited(1.0) && __isnormald(1.0) && __signbitd(-1.0));
  EXPECT(__fpclassifyd(0.0) == FP_ZERO && __fpclassifyf(1.0f) == FP_NORMAL);
  EXPECT(__isnanf(NAN) && __isinff(INFINITY) && __isnormalf(1.0f) && __signbitf(-0.0f) && __isfinitef(1.0f));
  EXPECT(__isnanl(NAN) && __isinfl(INFINITY) && __isnormall(1.0L) && __signbitl(-0.0L) && __isfinitel(1.0L));
  EXPECT(__fpclassifyl(0.0L) == FP_ZERO && __fpclassifyl(1.0L) == FP_NORMAL);

  /* frexp, ldexp, scalbn, modf, ilogb, logb */
  r = frexp(8.0, &e);
  EXPECT(r == 0.5 && e == 4);
  r = frexp(-0.75, &e);
  EXPECT(r == -0.75 && e == 0);
  r = frexp(tiny, &e);
  EXPECT(r == 0.5 && e == -1073);
  r = frexp(inf, &e);
  EXPECT(r == inf && e == 0);
  e = 5;
  r = frexp(nn, &e);
  EXPECT(isnan(r) && e == 0);
  e = 5;
  r = frexp(mz, &e);
  EXPECT(r == 0 && signbit(r) && e == 0);
  EXPECT(frexpf(8.0f, &e) == 0.5f && e == 4);
  EXPECT(ldexp(1.0, 10) == 1024.0 && ldexp(1.0, -1074) == tiny && ldexp(1.0, 1024) == inf && ldexp(tiny, 1074) == 1.0);
  EXPECT(ldexpf(1.0f, 127) == 0x1p127f && ldexpf(1.0f, 128) == finf);
  EXPECT(scalbn(3.0, 4) == 48.0 && scalbln(3.0, 4L) == 48.0 && scalbnf(3.0f, 4) == 48.0f);
  r = modf(-2.75, &ip);
  EXPECT(r == -0.75 && ip == -2.0);
  r = modf(inf, &ip);
  EXPECT(r == 0.0 && !signbit(r) && ip == inf);
  r = modf(-inf, &ip);
  EXPECT(r == 0.0 && signbit(r) && ip == -inf);
  EXPECT(modff(5.5f, &fip) == 0.5f && fip == 5.0f);
  EXPECT(ilogb(8.0) == 3 && ilogb(0.1) == -4 && ilogb(tiny) == -1074 && ilogb(0.0) == FP_ILOGB0 && ilogb(inf) == INT_MAX &&
         ilogb(nn) == FP_ILOGBNAN);
  EXPECT(ilogbf(0x1p-149f) == -149 && ilogbf(1.0f) == 0);
  EXPECT(logb(8.0) == 3.0 && logb(0.1) == -4.0 && logb(0.0) == -inf && logb(-inf) == inf);

  /* Integers from floating-point: rounding in the default mode, the Darwin names of the conversions */
  EXPECT(lrint(2.5) == 2 && lrint(3.5) == 4 && lrint(-2.5) == -2 && llrint(-3.5) == -4 && lrintf(2.5f) == 2);
  EXPECT(lround(2.5) == 3 && lround(-2.5) == -3 && llround(0.49999999999999994) == 0 && lroundf(-0.5f) == -1);
  EXPECT(llrint(0x1p62) == 0x4000000000000000LL && llround(-0x1p62) == -0x4000000000000000LL);
  EXPECT(round(2.5) == 3.0 && round(-2.5) == -3.0 && round(0.49999999999999994) == 0.0 && rint(2.5) == 2.0 && nearbyint(3.5) == 4.0);
  EXPECT(trunc(-2.9) == -2.0 && signbit(trunc(-0.5)) && floor(-0.5) == -1.0 && ceil(-0.5) == 0.0 && signbit(ceil(-0.5)));
  EXPECT(floor(0x1p52 + 1) == 0x1p52 + 1 && ceil(-0x1p52 - 1) == -0x1p52 - 1 && floorf(-0.5f) == -1.0f && ceilf(0.5f) == 1.0f);
  EXPECT(fmaf(2.0f, 3.0f, 1.0f) == 7.0f && fma(0x1p52 + 1, 0x1p52 + 1, -0x1p104 - 0x1p53) == 1.0);

  /* remquo, remainder, fmod */
  r = remquo(10.0, 3.0, &q);
  EXPECT(r == 1.0 && (q & 7) == 3);
  r = remquo(-10.0, 3.0, &q);
  EXPECT(r == -1.0 && q == -3);
  r = remquo(11.0, 3.0, &q);
  EXPECT(r == -1.0 && (q & 7) == 4);
  EXPECT(remainder(5.0, 2.0) == 1.0 && remainder(7.0, 2.0) == -1.0 && fmod(-7.0, 2.0) == -1.0 && signbit(fmod(-4.0, 2.0)));
  EXPECT(isnan(fmod(inf, 2.0)) && fmod(2.0, inf) == 2.0 && isnan(remainder(1.0, z)));

  /* lgamma_r and signgam */
  r = lgamma_r(-0.5, &sg);
  EXPECT(sg == -1 && fabs(r - 1.2655121234846454) < 1e-15);
  r = lgamma(-0.5);
  EXPECT(signgam == -1);
  r = lgamma(2.5);
  EXPECT(signgam == 1 && fabs(r - 0.2846828704729192) < 1e-15);
  EXPECT(tgamma(5.0) == 24.0 && close(tgamma(0.5), 1.7724538509055159, 2) && isinf(tgamma(0.0)) && isnan(tgamma(-1.0)));

  /* nan(), nextafter, nexttoward, copysign, fdim */
  EXPECT(isnan(nan("")) && isnan(nanf("")) && isnan(nan("123")));
  EXPECT(nextafter(1.0, 2.0) == 1.0 + 0x1p-52 && nextafter(1.0, 0.0) == 1.0 - 0x1p-53 && nextafter(0.0, 1.0) == tiny);
  EXPECT(nexttoward(1.0, 2.0L) == 1.0 + 0x1p-52 && nextafterf(1.0f, 2.0f) == 1.0f + 0x1p-23f);
  EXPECT(copysign(2.0, -0.0) == -2.0 && signbit(copysign(0.0, -1.0)) && fdim(3.0, 1.0) == 2.0 && fdim(1.0, 3.0) == 0.0);
  EXPECT(fmax(nn, 1.0) == 1.0 && fmin(1.0, nn) == 1.0 && isnan(fmax(nn, nn)) && fmax(-0.0, 0.0) == 0.0);

  /* The overflow and underflow limits of exp, pow and the like */
  EXPECT(exp(709.78) < inf && exp(709.79) == inf && exp(-744.0) > 0.0 && exp(-746.0) == 0.0 && exp(-inf) == 0.0);
  EXPECT(pow(2.0, 1023) == 0x1p1023 && pow(2.0, -1074) == tiny && pow(2.0, 1024) == inf && pow(-8.0, 1.0 / 3) != pow(-8.0, 1.0 / 3));
  EXPECT(pow(0.0, -1.0) == inf && pow(-0.0, -3.0) == -inf && pow(-0.0, 3.0) == 0.0 && signbit(pow(-0.0, 3.0)) && pow(nn, 0.0) == 1.0 &&
         pow(1.0, nn) == 1.0 && pow(-1.0, inf) == 1.0 && pow(10.0, 15) == 1e15 && pow(10.0, -2) == 0.01);
  EXPECT(log(0.0) == -inf && isnan(log(-1.0)) && log(1.0) == 0.0 && exp(0.0) == 1.0 && sqrt(-0.0) == 0.0 && signbit(sqrt(-0.0)) && isnan(sqrt(-1.0)));
  EXPECT(atan2(0.0, -1.0) == 3.141592653589793 && atan2(-0.0, -1.0) == -3.141592653589793 && atan2(1.0, 0.0) == 1.5707963267948966);
  EXPECT(hypot(3.0, 4.0) == 5.0 && hypot(inf, nn) == inf && hypot(1e308, 1e308) == 1.4142135623730951e308 && hypot(1e200, 1e200) == 1.4142135623730951e200);
  EXPECT(cbrt(27.0) == 3.0 && cbrt(-8.0) == -2.0 && sinh(0.0) == 0.0 && cosh(0.0) == 1.0 && tanh(inf) == 1.0 && sin(0.0) == 0.0);
  EXPECT(close(sin(1e22), -0.8522008497671888, 1) && close(cos(1e22), 0.52321478539513894, 1) && sin(0x1p1000) != 0 && tan(1.5707963267948966) > 1e16);

  /* The functions of Darwin that other systems do not have */
  EXPECT(__sinpi(0.5) == 1.0 && __sinpi(1.0) == 0.0 && __cospi(0.5) == 0.0 && __cospi(1.0) == -1.0 && __sinpi(-0.5) == -1.0 && __cospi(2.0) == 1.0);
  EXPECT(__sinpi(1.0 / 6) > 0.4999999999999999 && __sinpi(1.0 / 6) < 0.5000000000000001 && __sinpi(1e300) == 0.0 && isnan(__sinpi(inf)));
  EXPECT(__tanpi(0.25) > 0.9999999999999998 && __tanpi(0.25) < 1.0000000000000002 && __tanpi(0.5) == inf && __tanpi(1.5) == -inf &&
         __tanpi(1.0) == 0.0 && signbit(__tanpi(1.0)) && !signbit(__tanpi(2.0)) && __tanpi(-0.25) < -0.9999999999999998);
  EXPECT(__exp10(2.0) == 100.0 && __exp10(-2.0) == 0.01 && __exp10(22.0) == 1e22 && close(__exp10(0.5), 3.1622776601683795, 1) && __exp10(400.0) == inf && __exp10(-400.0) == 0.0);
  {
    double s, c;
    float fs, fc;
    struct pair_d pd;
    struct pair_f pf;

    t_sincos(0.0, &s, &c);
    EXPECT(s == 0.0 && c == 1.0);
    t_sincosf(0.0f, &fs, &fc);
    EXPECT(fs == 0.0f && fc == 1.0f);
    t_sincospi(0.25, &s, &c);
    EXPECT(close(s, c, 2) && close(s, 0.7071067811865476, 2));
    t_sincospif(0.5f, &fs, &fc);
    EXPECT(fs == 1.0f && fc == 0.0f);
    pd = t_sincos_stret(1.0);
    EXPECT(close(pd.s, 0.8414709848078965, 1) && close(pd.c, 0.5403023058681398, 1));
    pf = t_sincosf_stret(1.0f);
    EXPECT(pf.s > 0.84147f && pf.s < 0.84148f && pf.c > 0.54030f && pf.c < 0.54031f);
    pd = t_sincospi_stret(0.5);
    EXPECT(pd.s == 1.0 && pd.c == 0.0);
    pf = t_sincospif_stret(1.0f);
    EXPECT(pf.s == 0.0f && pf.c == -1.0f);
  }
}

#if __LDBL_MANT_DIG__ == 64
/* x87 long double: the results are checked to 4e-19 relative. */
static int near(long double a, long double b) {
  long double d = a > b ? a - b : b - a, m = b < 0 ? -b : b;
  return d <= m * 4e-19L;
}

static void ldouble(void) {
  volatile long double x = 1.5L, y = 0.1L, two = 2.0L;

  /* glibc's results */
  EXPECT(near(sinl(x), 0xf.f5bd4d9636c56f3p-4L));
  EXPECT(near(cosl(x), 0x9.0deaa7e2fcd3a1fp-7L));
  EXPECT(near(tanl(x), 0xe.19f6a85c43bbad3p+0L));
  EXPECT(near(expl(x), 0x8.f69ff327e2a0abfp-1L));
  EXPECT(near(logl(x), 0xc.f991f65fcc25f96p-5L));
  EXPECT(near(powl(x, 2.5L), 0xb.05cfeb4522aa265p-2L));
  EXPECT(near(atanl(x), 0xf.b985e940fb4d9p-4L));
  EXPECT(near(sqrtl(two), 0xb.504f333f9de6484p-3L));
  EXPECT(near(tanhl(y), 0xc.c1ebbcafa09cedfp-7L));
  EXPECT(near(expm1l(y), 0xd.763d9ad0069cd7bp-7L));
  EXPECT(near(log1pl(y), 0xc.331fbc9e23634ep-7L));
  EXPECT(near(erfl(x), 0xf.752aab89bd6fd8fp-4L));
  EXPECT(near(cbrtl(two), 0xa.14517cc6b945711p-3L));
  EXPECT(near(atan2l(y, x), 0x8.854e3b2f9b91e08p-7L));
  EXPECT(near(asinl(y), 0xc.d2493b01bc41e02p-7L));
  EXPECT(near(acosl(y), 0xb.c3d91671fac8055p-3L));
  EXPECT(near(sinhl(x), 0x8.8461d55eb530366p-2L));
  EXPECT(near(coshl(x), 0x9.68de10f11011218p-2L));
  EXPECT(near(log10l(x), 0xb.451445b05bfe15cp-6L));
  EXPECT(near(log2l(x), 0x9.5c01a39fbd687ap-4L));
  EXPECT(near(exp2l(x), 0xb.504f333f9de6484p-2L));
  EXPECT(near(hypotl(x, two), 0xap-2L));
  EXPECT(near(tgammal(x), 0xe.2dfc48da77b553dp-4L));
  EXPECT(near(lgammal(x), -0xf.75cad84a60c8a69p-7L));
  EXPECT(floorl(-1.5L) == -2.0L && ceill(1.5L) == 2.0L && truncl(-1.5L) == -1.0L && roundl(2.5L) == 3.0L && rintl(2.5L) == 2.0L && fabsl(-2.0L) == 2.0L);
  EXPECT(fmodl(7.5L, 2.0L) == 1.5L && remainderl(7.5L, 2.0L) == -0.5L && hypotl(3.0L, 4.0L) == 5.0L && ldexpl(1.0L, 16000) == 0x1p16000L);
  EXPECT(lrintl(2.5L) == 2 && llroundl(-2.5L) == -3 && ilogbl(0x1p-16000L) == -16000 && near(cbrtl(2.0L), 1.2599210498948731648L));
}
#endif

int main(void) {
  table();
  misc();
#if __LDBL_MANT_DIG__ == 64
  ldouble();
#endif
  if (failures)
    fprintf(stderr, "%d failures\n", failures);
  return failures > 100 ? 100 : failures;
}
