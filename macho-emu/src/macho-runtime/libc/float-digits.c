/* ecvt, fcvt and gcvt, the digits of a double as <stdlib.h> returned them before printf could. They use printf,
   which rounds exactly; the digits and the decimal exponent are those of David Gay's dtoa, which Darwin's use
   (a value of 0 has the exponent 1). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAXDIGITS 1100 /* more than the exact decimal digits of any double */

/* Room for the 309 integer digits of DBL_MAX, MAXDIGITS after them, a sign, a point and the null. */
static char ecvt_buf[MAXDIGITS + 320], fcvt_buf[MAXDIGITS + 320];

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

static int special(char* buf, double value, int* decpt, int* sign) {
  *sign = signbit(value) != 0;

  if (isfinite(value))
    return 0;

  strcpy(buf, isnan(value) ? "NaN" : "Infinity");
  *decpt = 9999;
  return 1;
}

/* ndigit significant digits. */
static char* significant(char* buf, double value, int ndigit, int* decpt) {
  int n = ndigit < 1 ? 1 : ndigit > MAXDIGITS ? MAXDIGITS : ndigit;

  snprintf(buf, sizeof ecvt_buf, "%.*e", n - 1, fabs(value));
  *decpt = atoi(strchr(buf, 'e') + 1) + 1;
  digits_only(buf);

  if (ndigit < 1)
    buf[0] = 0;
  return buf;
}

char* ecvt(double value, int ndigit, int* decpt, int* sign) {
  if (special(ecvt_buf, value, decpt, sign))
    return ecvt_buf;
  return significant(ecvt_buf, value, ndigit, decpt);
}

/* ndigit digits after the point; a negative ndigit rounds before it. */
char* fcvt(double value, int ndigit, int* decpt, int* sign) {
  if (special(fcvt_buf, value, decpt, sign))
    return fcvt_buf;

  if (ndigit > MAXDIGITS)
    ndigit = MAXDIGITS;

  if (value == 0) {
    int n = ndigit < 0 ? 1 : ndigit + 1;

    memset(fcvt_buf, '0', n);
    fcvt_buf[n] = 0;
    *decpt = 1;
    return fcvt_buf;
  }

  if (ndigit < 0) {
    snprintf(fcvt_buf, sizeof fcvt_buf, "%.0e", fabs(value));
    int n = atoi(strchr(fcvt_buf, 'e') + 1) + 1 + ndigit;

    if (n > 0)
      return significant(fcvt_buf, value, n, decpt);
    ndigit = 0; /* the value may round up to one digit, or to nothing */
  }

  snprintf(fcvt_buf, sizeof fcvt_buf, "%.*f", ndigit, fabs(value));
  int all = digits_only(fcvt_buf), zeros = strspn(fcvt_buf, "0");

  memmove(fcvt_buf, fcvt_buf + zeros, all - zeros + 1);
  *decpt = all == zeros ? -ndigit : all - ndigit - zeros;
  return fcvt_buf;
}

char* gcvt(double value, int ndigit, char* buf) {
  sprintf(buf, "%.*g", ndigit, value);
  return buf;
}
