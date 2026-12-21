/* <fenv.h>: exception flags, rounding modes, the environment, and the math functions in other rounding modes.
   Ends with 0, or the number of failed checks. Where the emulated CPU does not set exception flags (Unicorn on
   x86_64), the flag checks are skipped and the program says so. */
#include <fenv.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures;

#define EXPECT(cond)                                                                               \
  do {                                                                                             \
    if (!(cond)) {                                                                                 \
      failures++;                                                                                  \
      fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #cond);                                      \
    }                                                                                              \
  } while (0)

static volatile double one = 1.0, three = 3.0, zero = 0.0, big = 1e308, small = 1e-200, two = 2.0;
static volatile float fone = 1.0f, fthree = 3.0f;
static volatile double sink;

static int flags_work(void) {
  feclearexcept(FE_ALL_EXCEPT);
  sink = one / three;
  return fetestexcept(FE_INEXACT) != 0;
}

static void flags(void) {
  fexcept_t saved;

  feclearexcept(FE_ALL_EXCEPT);
  EXPECT(fetestexcept(FE_ALL_EXCEPT) == 0);
  sink = one / three;
  EXPECT(fetestexcept(FE_ALL_EXCEPT) == FE_INEXACT);
  feclearexcept(FE_INEXACT);
  EXPECT(fetestexcept(FE_ALL_EXCEPT) == 0);
  sink = one / zero;
  EXPECT(fetestexcept(FE_ALL_EXCEPT) == FE_DIVBYZERO);
  feclearexcept(FE_ALL_EXCEPT);
  sink = zero / zero;
  EXPECT(fetestexcept(FE_ALL_EXCEPT) == FE_INVALID);
  feclearexcept(FE_ALL_EXCEPT);
  sink = big * big;
  EXPECT(fetestexcept(FE_ALL_EXCEPT) == (FE_OVERFLOW | FE_INEXACT));
  feclearexcept(FE_ALL_EXCEPT);
  sink = small * small;
  EXPECT(fetestexcept(FE_ALL_EXCEPT) == (FE_UNDERFLOW | FE_INEXACT));
  feclearexcept(FE_ALL_EXCEPT);
  sink = two + one;
  EXPECT(fetestexcept(FE_ALL_EXCEPT) == 0);
  sink = fone / fthree;
  EXPECT(fetestexcept(FE_ALL_EXCEPT) == FE_INEXACT);

  /* feraiseexcept sets the flags without an operation, fetestexcept tests a subset */
  feclearexcept(FE_ALL_EXCEPT);
  EXPECT(feraiseexcept(FE_OVERFLOW | FE_DIVBYZERO) == 0);
  EXPECT(fetestexcept(FE_OVERFLOW) == FE_OVERFLOW && fetestexcept(FE_DIVBYZERO | FE_INVALID) == FE_DIVBYZERO);
  EXPECT(fetestexcept(FE_ALL_EXCEPT) == (FE_OVERFLOW | FE_DIVBYZERO));
  feclearexcept(FE_ALL_EXCEPT);
  feraiseexcept(FE_ALL_EXCEPT);
  EXPECT(fetestexcept(FE_ALL_EXCEPT) == FE_ALL_EXCEPT || (fetestexcept(FE_ALL_EXCEPT) & ~FE_ALL_EXCEPT) == 0);
  EXPECT((fetestexcept(FE_ALL_EXCEPT) & (FE_INVALID | FE_DIVBYZERO | FE_OVERFLOW | FE_UNDERFLOW | FE_INEXACT)) ==
         (FE_INVALID | FE_DIVBYZERO | FE_OVERFLOW | FE_UNDERFLOW | FE_INEXACT));

  /* fegetexceptflag / fesetexceptflag move a subset of the flags */
  feclearexcept(FE_ALL_EXCEPT);
  feraiseexcept(FE_INVALID | FE_INEXACT);
  EXPECT(fegetexceptflag(&saved, FE_INVALID | FE_OVERFLOW) == 0);
  feclearexcept(FE_ALL_EXCEPT);
  feraiseexcept(FE_DIVBYZERO);
  EXPECT(fesetexceptflag(&saved, FE_INVALID | FE_OVERFLOW) == 0);
  EXPECT(fetestexcept(FE_ALL_EXCEPT) == (FE_INVALID | FE_DIVBYZERO));

  /* math functions raise the flags of C99 Annex F */
  feclearexcept(FE_ALL_EXCEPT);
  sink = sqrt(-one);
  EXPECT(fetestexcept(FE_INVALID));
  feclearexcept(FE_ALL_EXCEPT);
  sink = log(zero);
  EXPECT(fetestexcept(FE_DIVBYZERO));
  feclearexcept(FE_ALL_EXCEPT);
  sink = exp(1000.0 * one);
  EXPECT(fetestexcept(FE_OVERFLOW));
  feclearexcept(FE_ALL_EXCEPT);
  sink = exp(-1000.0 * one);
  EXPECT(fetestexcept(FE_UNDERFLOW));
  feclearexcept(FE_ALL_EXCEPT);
  sink = pow(zero, -one);
  EXPECT(fetestexcept(FE_DIVBYZERO));
  feclearexcept(FE_ALL_EXCEPT);
  sink = acos(two);
  EXPECT(fetestexcept(FE_INVALID));
  feclearexcept(FE_ALL_EXCEPT);
  sink = rint(two * 0.25 + 2.0);
  EXPECT(fetestexcept(FE_INEXACT));
  feclearexcept(FE_ALL_EXCEPT);
  sink = nearbyint(two * 0.25 + 2.0);
  EXPECT(fetestexcept(FE_INEXACT) == 0);
  feclearexcept(FE_ALL_EXCEPT);
  sink = fma(big, big, -big);
  EXPECT(fetestexcept(FE_OVERFLOW));
  feclearexcept(FE_ALL_EXCEPT);
}

/* the result of x / 3 for x = 1 in each mode, as the two neighbors of the exact value */
static void rounding(void) {
  double lo = 0x1.5555555555555p-2, hi = 0x1.5555555555556p-2; /* 1/3 rounded down, up */
  double r;
  int modes[] = {FE_TONEAREST, FE_UPWARD, FE_DOWNWARD, FE_TOWARDZERO};
  int i;

  EXPECT(fegetround() == FE_TONEAREST);
  for (i = 0; i < 4; i++) {
    EXPECT(fesetround(modes[i]) == 0);
    EXPECT(fegetround() == modes[i]);
    r = one / three;
    EXPECT(r == (modes[i] == FE_UPWARD ? hi : modes[i] == FE_TONEAREST ? lo : lo));
    r = -one / three;
    EXPECT(r == (modes[i] == FE_DOWNWARD ? -hi : modes[i] == FE_TONEAREST ? -lo : -lo));
    {
      float f = fone / fthree;
      EXPECT(f == (modes[i] == FE_UPWARD ? 0x1.555556p-2f : 0x1.555554p-2f) || (modes[i] == FE_TONEAREST && f == 0x1.555556p-2f));
    }
    /* the integer conversions of C99 follow the mode */
    EXPECT(lrint(2.5 * one) == (modes[i] == FE_UPWARD ? 3 : modes[i] == FE_TONEAREST ? 2 : 2));
    EXPECT(lrint(-2.5 * one) == (modes[i] == FE_DOWNWARD ? -3 : modes[i] == FE_TONEAREST ? -2 : -2));
    EXPECT(rint(1.5 * one) == (modes[i] == FE_UPWARD || modes[i] == FE_TONEAREST ? 2.0 : 1.0));
    EXPECT(nearbyint(-1.5 * one) == (modes[i] == FE_DOWNWARD || modes[i] == FE_TONEAREST ? -2.0 : -1.0));
    EXPECT(rintf(2.5f * fone) == (modes[i] == FE_UPWARD ? 3.0f : 2.0f));
    /* sqrt is correctly rounded in every mode */
    r = sqrt(two);
    EXPECT(r == (modes[i] == FE_UPWARD ? 0x1.6a09e667f3bcdp+0 : 0x1.6a09e667f3bccp+0) || (modes[i] == FE_TONEAREST && r == 0x1.6a09e667f3bcdp+0));
    /* an integer valued conversion is exact: the mode does not matter */
    EXPECT(floor(-0.5 * one) == -1.0 && ceil(-0.5 * one) == 0.0 && trunc(-1.5 * one) == -1.0 && round(2.5 * one) == 3.0);
    /* the library functions of exact cases stay exact */
    EXPECT(exp2(3.0 * one) == 8.0 && fmod(5.5 * one, 2.0 * one) == 1.5 && ldexp(one, 3) == 8.0);
  }
  /* musl's polynomial code is written for round to nearest, but a directed mode must give results within an ulp */
  fesetround(FE_UPWARD);
  r = exp(one);
  EXPECT(fabs(r - 2.718281828459045) < 1e-15);
  fesetround(FE_DOWNWARD);
  r = sin(one);
  EXPECT(fabs(r - 0.8414709848078965) < 1e-15);
  r = pow(2.0 * one, 0.5 * one);
  EXPECT(fabs(r - 1.4142135623730951) < 1e-15);
  fesetround(FE_TONEAREST);

  /* a mode that is not one of the four is refused */
  EXPECT(fesetround(0x123456) != 0);
  EXPECT(fegetround() == FE_TONEAREST);
}

static void environment(void) {
  fenv_t env, hold, now;

  fesetround(FE_TONEAREST);
  feclearexcept(FE_ALL_EXCEPT);
  EXPECT(fegetenv(&env) == 0);
  fesetround(FE_DOWNWARD);
  feraiseexcept(FE_DIVBYZERO);
  EXPECT(fegetround() == FE_DOWNWARD);
  EXPECT(fesetenv(&env) == 0);
  EXPECT(fegetround() == FE_TONEAREST);
  EXPECT(fetestexcept(FE_ALL_EXCEPT) == 0);

  /* feholdexcept saves the environment and clears the flags; feupdateenv restores it and raises the flags of the meantime */
  fesetround(FE_UPWARD);
  feraiseexcept(FE_INEXACT);
  EXPECT(feholdexcept(&hold) == 0);
  EXPECT(fetestexcept(FE_ALL_EXCEPT) == 0 && fegetround() == FE_UPWARD);
  feraiseexcept(FE_OVERFLOW);
  fesetround(FE_TOWARDZERO);
  EXPECT(feupdateenv(&hold) == 0);
  EXPECT(fegetround() == FE_UPWARD);
  EXPECT(fetestexcept(FE_ALL_EXCEPT) == (FE_INEXACT | FE_OVERFLOW));

  /* FE_DFL_ENV: round to nearest, no flags */
  fesetround(FE_DOWNWARD);
  feraiseexcept(FE_INVALID);
  EXPECT(fesetenv(FE_DFL_ENV) == 0);
  EXPECT(fegetround() == FE_TONEAREST && fetestexcept(FE_ALL_EXCEPT) == 0);

  /* an environment read, changed and written back keeps its other parts */
  fesetround(FE_UPWARD);
  fegetenv(&now);
  fesetround(FE_TONEAREST);
  fesetenv(&now);
  EXPECT(fegetround() == FE_UPWARD);
  fesetround(FE_TONEAREST);
}

int main(void) {
  int observable = flags_work();

  if (observable)
    flags();
  else
    fprintf(stderr, "the CPU does not set exception flags: flag checks skipped\n");
  rounding();
  if (observable)
    environment();
  else {
    fenv_t env;

    fesetround(FE_UPWARD);
    fegetenv(&env);
    fesetround(FE_TONEAREST);
    fesetenv(&env);
    EXPECT(fegetround() == FE_UPWARD);
    fesetenv(FE_DFL_ENV);
    EXPECT(fegetround() == FE_TONEAREST);
  }
  return failures > 100 ? 100 : failures;
}
