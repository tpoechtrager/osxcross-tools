/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* ecvt, fcvt and gcvt, the digits of a double as <stdlib.h> returned them before printf could. They use printf,
   which rounds exactly. The results for zero, infinity, NaN, a digit count of zero and negative digit counts, and
   the formats of gcvt, are the ones macOS 26 gives. */
#include <locale.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAXDIGITS 1100 /* more than the exact decimal digits of any double */

/* Room for a negative fcvt count of MAXDIGITS, which gives as many zeros twice, and for the 309 integer digits of
   DBL_MAX with a point, an exponent and the null. */
static char ecvt_buf[2 * MAXDIGITS + 320], fcvt_buf[2 * MAXDIGITS + 320];

/* Keeps the digits of s (a printf result, up to an exponent) and returns their number. The point of the locale
   can be another character. */
static int digits_only(char* s) {
  int n = 0;

  for (const char* p = s; *p && *p != 'e'; p++)
    if (*p >= '0' && *p <= '9')
      s[n++] = *p;
  s[n] = 0;
  return n;
}

/* A digit count of zero gives an empty string whatever the value is. */
static int special(char* buf, double value, int ndigit, int zero_decpt, int* decpt, int* sign) {
  *sign = value < 0;
  *decpt = 0;

  if (ndigit == 0) {
    buf[0] = 0;
    return 1;
  }

  *sign = signbit(value) != 0;

  if (!isfinite(value)) {
    strcpy(buf, isnan(value) ? "nan" : "inf");
    return 1;
  }

  if (value == 0) {
    int n = abs(ndigit);

    memset(buf, '0', n);
    buf[n] = 0;
    *sign = 0;
    *decpt = zero_decpt;
    return 1;
  }

  return 0;
}

static int clamp(int ndigit) {
  return ndigit > MAXDIGITS ? MAXDIGITS : ndigit < -MAXDIGITS ? -MAXDIGITS : ndigit;
}

/* n significant digits, n > 0. */
static char* significant(char* buf, double value, int n, int* decpt) {
  snprintf(buf, sizeof ecvt_buf, "%.*e", n - 1, fabs(value));
  *decpt = atoi(strchr(buf, 'e') + 1) + 1;
  digits_only(buf);
  return buf;
}

static void pad_zeros(char* s, int length) {
  int n = strlen(s);

  if (n < length) {
    memset(s + n, '0', length - n);
    s[length] = 0;
  }
}

/* ndigit significant digits; a negative ndigit gives one digit and fills up with zeros. */
char* ecvt(double value, int ndigit, int* decpt, int* sign) {
  ndigit = clamp(ndigit);

  if (special(ecvt_buf, value, ndigit, 1, decpt, sign))
    return ecvt_buf;

  significant(ecvt_buf, value, ndigit < 0 ? 1 : ndigit, decpt);

  if (ndigit < 0)
    pad_zeros(ecvt_buf, -ndigit);
  return ecvt_buf;
}

/* Rounds to a multiple of 10^places (places > 0) and writes the digits up to the decimal point, then places more
   zeros. */
static void round_left(double value, int places, int* decpt) {
  snprintf(fcvt_buf, sizeof fcvt_buf, "%.*e", MAXDIGITS, fabs(value)); /* exact */
  int before = atoi(strchr(fcvt_buf, 'e') + 1) + 1;                    /* digits before the point */

  if (before > places) {
    significant(fcvt_buf, value, before - places, decpt);
  } else {
    /* The value rounds to 10^places if it is more than half of it, else to zero. */
    digits_only(fcvt_buf);
    int up = before == places && (fcvt_buf[0] > '5' || (fcvt_buf[0] == '5' && fcvt_buf[1 + strspn(fcvt_buf + 1, "0")]));

    strcpy(fcvt_buf, up ? "1" : "");
    *decpt = up ? places + 1 : places;
  }

  pad_zeros(fcvt_buf, *decpt + places);
}

/* ndigit digits after the point; a negative ndigit rounds before it. */
char* fcvt(double value, int ndigit, int* decpt, int* sign) {
  ndigit = clamp(ndigit);

  if (special(fcvt_buf, value, ndigit, 0, decpt, sign))
    return fcvt_buf;

  if (ndigit < 0) {
    round_left(value, -ndigit, decpt);
    return fcvt_buf;
  }

  snprintf(fcvt_buf, sizeof fcvt_buf, "%.*f", ndigit, fabs(value));
  int all = digits_only(fcvt_buf), zeros = strspn(fcvt_buf, "0");

  memmove(fcvt_buf, fcvt_buf + zeros, all - zeros + 1);
  *decpt = all == zeros ? -ndigit : all - ndigit - zeros;
  return fcvt_buf;
}

/* At most ndigit significant digits without trailing zeros, with an exponent below 0.1 and when there are more
   integer digits than ndigit. A point follows the first digit of the exponent form even when no digit follows it.
   No digits are written for ndigit 0, and only ndigit characters of infinity and NaN. */
char* gcvt(double value, int ndigit, char* buf) {
  if (ndigit == 0) {
    buf[0] = 0;
    return buf;
  }

  if (!isfinite(value)) {
    const char* s = isnan(value) ? (signbit(value) ? "-nan" : "nan") : (value < 0 ? "-inf" : "inf");
    size_t n = strlen(s);

    if (ndigit > 0 && (size_t)ndigit < n)
      n = ndigit;
    memcpy(buf, s, n);
    buf[n] = 0;
    return buf;
  }

  char digits[MAXDIGITS + 320];
  int decpt = 1, n = ndigit < 0 ? 1 : ndigit > MAXDIGITS ? MAXDIGITS : ndigit;

  if (value == 0)
    strcpy(digits, "0");
  else
    significant(digits, value, n, &decpt);

  for (int i = strlen(digits); i > 1 && digits[i - 1] == '0'; i--)
    digits[i - 1] = 0;

  const char* point = localeconv()->decimal_point;
  const char* minus = signbit(value) ? "-" : "";
  int length = strlen(digits);

  if (decpt < 0 || decpt > ndigit)
    sprintf(buf, "%s%c%s%se%+03d", minus, digits[0], point, digits + 1, decpt - 1);
  else if (decpt == 0)
    sprintf(buf, "%s0%s%s", minus, point, digits);
  else if (decpt >= length) {
    int at = sprintf(buf, "%s%s", minus, digits);

    memset(buf + at, '0', decpt - length);
    buf[at + decpt - length] = 0;
  } else
    sprintf(buf, "%s%.*s%s%s", minus, decpt, digits, point, digits + decpt);
  return buf;
}
