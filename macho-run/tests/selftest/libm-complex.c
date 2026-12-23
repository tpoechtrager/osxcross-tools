/* <complex.h>: values of glibc for the double and float functions at a point, and the special values of C99 Annex G.
   Each part must be within 8e-16 (float: 2e-6) of the expected value, relative. */
#include <complex.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures;

static int near(double a, double b, double rel) {
  double d = fabs(a - b), m = fabs(b);

  if (isnan(a) || isnan(b))
    return isnan(a) && isnan(b);
  if (isinf(b))
    return a == b;
  return d <= m * rel || d <= 1e-300;
}

static void check(const char* what, double complex got, double re, double im) {
  double tol = 8e-16;

  if (!near(creal(got), re, tol) || !near(cimag(got), im, tol)) {
    failures++;
    fprintf(stderr, "FAIL %s = (%.17g, %.17g), expected (%.17g, %.17g)\n", what, creal(got), cimag(got), re, im);
  }
}

static void checkf(const char* what, float complex got, float re, float im) {
  if (!near(crealf(got), re, 2e-6) || !near(cimagf(got), im, 2e-6)) {
    failures++;
    fprintf(stderr, "FAIL %s = (%.9g, %.9g), expected (%.9g, %.9g)\n", what, crealf(got), cimagf(got), re, im);
  }
}

#define EXPECT(cond)                                                                               \
  do {                                                                                             \
    if (!(cond)) {                                                                                 \
      failures++;                                                                                  \
      fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #cond);                                      \
    }                                                                                              \
  } while (0)

int main(void) {
  volatile double complex z = 1.5 + 0.5 * I, w = -2.0 + 1.0 * I;
  volatile float complex zf = 1.5f + 0.5f * I;

  EXPECT(creal(z) == 1.5 && cimag(z) == 0.5 && creal(conj(z)) == 1.5 && cimag(conj(z)) == -0.5);
  /* values from glibc; the two arguments are z = 1.5 + 0.5i and w = -2 + 1i */
  check("cexp", cexp(z), 0x1.f76e40f291b65p+1, 0x1.130682c946f74p+1);
  check("clog", clog(z), 0x1.d5240f0e0e078p-2, 0x1.4978fa3269ee1p-2);
  check("csqrt", csqrt(z), 0x1.3dbf124341e4ep+0, 0x1.9c814e69d0c59p-3);
  check("csin", csin(z), 0x1.1ff2f97a9d21ap+0, 0x1.2df6c00b34277p-5);
  check("ccos", ccos(z), 0x1.46b7c66a751e7p-4, -0x1.0a21e8b113f9ep-1);
  check("ctan", ctan(z), 0x1.0545d66d286e6p-2, 0x1.0ff96af61cddp+1);
  check("csinh", csinh(z), 0x1.de5dc88496e4p+0, 0x1.20b7d83b49a6p+0);
  check("ccosh", ccosh(z), 0x1.083f5cb046445p+1, 0x1.05552d5744488p+0);
  check("ctanh", ctanh(z), 0x1.e384db27d2701p-1, 0x1.44e9b8327f132p-4);
  check("casin", casin(z), 0x1.2bd0f64fd8c12p+0, 0x1.11be5e579da07p+0);
  check("cacos", cacos(z), 0x1.993afbd1a841bp-2, -0x1.11be5e579da07p+0);
  check("catan", catan(z), 0x1.0468a8ace4df6p+0, 0x1.2cf25fad8f1c4p-3);
  check("casinh", casinh(z), 0x1.39f913d7fab18p+0, 0x1.180d0d5c1e5c8p-2);
  check("cacosh", cacosh(z), 0x1.11be5e579da07p+0, 0x1.993afbd1a841bp-2);
  check("catanh", catanh(z), 0x1.485042b318c51p-1, 0x1.46dc09ec29433p+0);
  check("cexp", cexp(w), 0x1.2b81f02dce73ap-4, 0x1.d2749568d34e3p-4);
  check("clog", clog(w), 0x1.9c041f7ed8d34p-1, 0x1.56c6e7397f5aep+1);
  check("csqrt", csqrt(w), 0x1.5fce63a0fd5edp-2, 0x1.749199c6dc181p+0);
  check("csin", csin(w), -0x1.6732d2bdcf47fp+0, -0x1.f4cb29f9f222cp-2);
  check("ccos", ccos(w), -0x1.48c7a395ae88dp-1, 0x1.119041871a17bp+0);
  check("ctan", ctan(w), 0x1.f29a36a04911ep-3, 0x1.2aaf3a33e83dep+0);
  check("casin", casin(w), -0x1.103d9afa861f4p+0, 0x1.78276f9861c4bp+0);
  check("cacos", cacos(w), 0x1.512ea81f64786p+1, -0x1.78276f9861c4bp+0);
  check("catan", catan(w), -0x1.2d97c7f3321d2p+0, 0x1.62e42fefa39efp-3);
  check("casinh", casinh(w), -0x1.87506c7cc99bfp+0, 0x1.b55416c582a87p-2);
  check("cacosh", cacosh(w), 0x1.78276f9861c4bp+0, 0x1.512ea81f64786p+1);
  check("catanh", catanh(w), -0x1.9c041f7ed8d33p-2, 0x1.56c6e7397f5aep+0);
  check("cpow", cpow(z, w), 0x1.23d317a82f3b5p-2, -0x1.b5c175b686cc4p-5);
  checkf("cexpf", cexpf(zf), 0x1.f76e4p+1, 0x1.130682p+1);
  checkf("clogf", clogf(zf), 0x1.d5241p-2, 0x1.4978fap-2);
  checkf("csqrtf", csqrtf(zf), 0x1.3dbf12p+0, 0x1.9c814ep-3);
  checkf("csinf", csinf(zf), 0x1.1ff2fap+0, 0x1.2df6bep-5);
  checkf("ccosf", ccosf(zf), 0x1.46b7c4p-4, -0x1.0a21e8p-1);
  checkf("ctanf", ctanf(zf), 0x1.0545d8p-2, 0x1.0ff96cp+1);
  checkf("csinhf", csinhf(zf), 0x1.de5dc6p+0, 0x1.20b7d8p+0);
  checkf("ccoshf", ccoshf(zf), 0x1.083f5cp+1, 0x1.05552ep+0);
  checkf("ctanhf", ctanhf(zf), 0x1.e384dcp-1, 0x1.44e9bap-4);
  checkf("casinf", casinf(zf), 0x1.2bd0f6p+0, 0x1.11be5ep+0);
  checkf("cacosf", cacosf(zf), 0x1.993afep-2, -0x1.11be5ep+0);
  checkf("catanf", catanf(zf), 0x1.0468a8p+0, 0x1.2cf26p-3);
  checkf("casinhf", casinhf(zf), 0x1.39f912p+0, 0x1.180d0ep-2);
  checkf("cacoshf", cacoshf(zf), 0x1.11be5ep+0, 0x1.993afep-2);
  checkf("catanhf", catanhf(zf), 0x1.485042p-1, 0x1.46dc0ap+0);
  EXPECT(isinf(creal(cproj(__builtin_complex(__builtin_inf(), 1.0)))) && cimag(cproj(__builtin_complex(-__builtin_inf(), -1.0))) == -0.0 &&
         signbit(cimag(cproj(__builtin_complex(-__builtin_inf(), -1.0)))));
  EXPECT(cabs(3.0 + 4.0 * I) == 5.0 && carg(-1.0 + 0.0 * I) == 3.141592653589793 && cabsf(3.0f + 4.0f * I) == 5.0f);
  EXPECT(carg(__builtin_complex(-1.0, -0.0)) == -3.141592653589793 && cabs(__builtin_complex(__builtin_inf(), __builtin_nan(""))) == INFINITY &&
         isnan(cabs(__builtin_complex(__builtin_nan(""), 1.0))));
  /* special values (C99 Annex G) */
  EXPECT(creal(cexp(0.0 * I)) == 1.0 && cimag(cexp(0.0 * I)) == 0.0);
  EXPECT(creal(cexp(__builtin_complex(-__builtin_inf(), 1.0))) == 0.0 && creal(cexp(__builtin_complex(__builtin_inf(), 0.0))) == INFINITY &&
         cimag(cexp(__builtin_complex(__builtin_inf(), 0.0))) == 0.0);
  EXPECT(creal(csqrt(-4.0 + 0.0 * I)) == 0.0 && cimag(csqrt(-4.0 + 0.0 * I)) == 2.0 && cimag(csqrt(__builtin_complex(-4.0, -0.0))) == -2.0);
  EXPECT(creal(clog(0.0 + 0.0 * I)) == -INFINITY && creal(clog(-1.0 + 0.0 * I)) == 0.0 && cimag(clog(-1.0 + 0.0 * I)) == 3.141592653589793);
  EXPECT(creal(cpow(2.0 + 0.0 * I, 10.0 + 0.0 * I)) > 1023.99999999 && creal(cpow(2.0 + 0.0 * I, 10.0 + 0.0 * I)) < 1024.00000001);
  return failures > 100 ? 100 : failures;
}
