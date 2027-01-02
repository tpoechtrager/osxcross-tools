/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* finite, drem, gamma and significand: <math.h> declares them for macOS on Intel only. */
#include <math.h>

int finite(double x) {
  return __builtin_isfinite(x);
}

double drem(double x, double y) {
  return remainder(x, y);
}

/* On Darwin gamma is tgamma, not lgamma as on other systems. */
double gamma(double x) {
  return tgamma(x);
}

double significand(double x) {
  if (x == 0 || !__builtin_isfinite(x))
    return x;
  return scalbn(x, -ilogb(x));
}
