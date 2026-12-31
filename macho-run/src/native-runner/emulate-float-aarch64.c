/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-or-later                          *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  as published by the Free Software Foundation; either version 2     *
 *  or (at your option) any later version; see macho-run/COPYING.      *
 ***********************************************************************/

/* Emulation of the instructions of FRINTTS, JSCVT and of FCMA in single and
 * double precision. See emulate-aarch64.h. */
#include "emulate-aarch64.h"

#define FPCR_FZ (1u << 24)

/* The cumulative bits of FPSR. */
#define FPSR_IOC 1u
#define FPSR_IXC (1u << 4)
#define FPSR_IDC (1u << 7)

/* The integer part of a double modulo 2^32, as JavaScript converts a number. Z
 * says whether that was exact: not for -0, a fraction, a subnormal number, a
 * number out of range, an infinity or a NaN. */
static void fjcvtzs(uint32_t insn, struct mrun_state *s) {
  uint64_t value = s->v[RN(insn)][0], fraction = value & ((1ull << 52) - 1),
           magnitude = 0;
  int negative = (int)(value >> 63), exponent = (int)(value >> 52 & 0x7ff),
      exact = 0;
  uint32_t flags = 0;

  if (exponent == 0x7ff) {
    flags = FPSR_IOC;
  } else if (exponent == 0) {
    if (fraction && (*s->fpcr & FPCR_FZ))
      flags = FPSR_IDC; /* the zero is not exact: Z stays 0 */
    else if (fraction)
      flags = FPSR_IXC;
    else
      exact = !negative;
  } else {
    uint64_t significand = fraction | 1ull << 52;
    int shift = exponent - 1023 - 52, inexact = 0, out_of_range;

    if (shift >= 0) {
      magnitude = shift < 64 ? significand << shift : 0;
      out_of_range = 1; /* at least 2^52 */
    } else {
      inexact = shift < -52 || (significand & ((1ull << -shift) - 1)) != 0;
      magnitude = shift < -52 ? 0 : significand >> -shift;
      out_of_range = magnitude > 0x7fffffffull + (unsigned)negative;
    }

    if (out_of_range)
      flags = FPSR_IOC;
    else if (inexact)
      flags = FPSR_IXC;
    else
      exact = 1;
  }

  if (RD(insn) != 31)
    s->x[RD(insn)] = (uint32_t)(negative ? -magnitude : magnitude);
  *s->fpsr |= flags;
  /* N, C and V are 0 */
  *s->pstate = (*s->pstate & ~0xf0000000ull) | (uint64_t)exact << 30;
}

/* Element I of BITS bits, 32 or 64. */
static uint64_t element(const uint64_t *v, unsigned i, unsigned bits) {
  return bits == 64 ? v[i] : (uint32_t)(v[i / 2] >> i % 2 * 32);
}

/* fcmla and fcadd: the elements are pairs of a real and an imaginary part. The
 * order of the operands decides which NaN the result takes, and FPNeg flips the
 * sign of a NaN too. */
static void complex_arithmetic(uint32_t insn, struct mrun_state *s) {
  unsigned bits = insn >> 22 & 1 ? 64 : 32;
  int by_element = insn >> 24 & 1, add = !by_element && (insn >> 13 & 1);
  unsigned rotation = by_element ? insn >> 13 & 3
                      : add      ? insn >> 12 & 1
                                 : insn >> 11 & 3;
  unsigned pairs = (insn >> 30 & 1 ? 128 : 64) / (2 * bits);
  const uint64_t sign = 1ull << (bits - 1);
  uint64_t result[2] = {0, 0};
  uint32_t flags = 0;

  for (unsigned p = 0; p < pairs; p++) {
    unsigned q = by_element ? insn >> 11 & 1 : p;
    uint64_t value[2];

    for (unsigned part = 0; part < 2; part++) {
      uint64_t d = element(s->v[RD(insn)], 2 * p + part, bits);

      if (add) { /* #90 adds i * m, #270 subtracts it */
        uint64_t m = element(s->v[RM(insn)], 2 * q + (part ^ 1), bits) ^
                     (part == rotation ? sign : 0);
        uint64_t n = element(s->v[RN(insn)], 2 * p + part, bits);

        value[part] = bits == 64 ? float_add64(n, m, *s->fpcr, &flags)
                                 : float_add32(n, m, *s->fpcr, &flags);
      } else {
        /* #90 and #270 take the imaginary part of n, #90 and #180 negate the
         * real part, ... */
        unsigned n_part = rotation & 1, m_part = part ^ n_part;
        int negate = part == 0 ? rotation == 1 || rotation == 2 : rotation >= 2;
        uint64_t n = element(s->v[RN(insn)], 2 * p + n_part, bits);
        uint64_t m =
            element(s->v[RM(insn)], 2 * q + m_part, bits) ^ (negate ? sign : 0);

        value[part] = bits == 64 ? float_fma64(d, n, m, *s->fpcr, &flags)
                                 : float_fma32(d, n, m, *s->fpcr, &flags);
      }
    }

    if (bits == 64) {
      result[0] = value[0];
      result[1] = value[1];
    } else {
      result[p] = value[0] | value[1] << 32;
    }
  }

  s->v[RD(insn)][0] = result[0];
  s->v[RD(insn)][1] = result[1];
  *s->fpsr |= flags;
}

/* VALUE, a number of BITS bits, rounded to an integer of LIMIT bits (32 or 64)
 * and returned in its own format. A NaN, an infinity and a number whose integer
 * is out of range give -2^(LIMIT - 1) and raise Invalid Operation. */
static uint64_t round_to_integer(uint64_t value, unsigned bits, unsigned limit,
                                 unsigned rounding, int fz, uint32_t *flags) {
  const unsigned mantissa = bits == 64 ? 52 : 23;
  const int bias = bits == 64 ? 1023 : 127, top = bits == 64 ? 0x7ff : 0xff;
  const uint64_t sign = value & 1ull << (bits - 1),
                 fraction = value & ((1ull << mantissa) - 1);
  const int exponent = (int)(value >> mantissa & (unsigned)top);
  const uint64_t too_large =
      sign | 1ull << (bits - 1) | (uint64_t)(bias + (int)limit - 1) << mantissa;
  const int unbiased = exponent - bias;

  if (exponent == top) {
    *flags |= FPSR_IOC;
    return too_large;
  }
  if (exponent == 0) {
    if (!fraction)
      return value;
    if (fz) {
      *flags |= FPSR_IDC;
      return sign;
    }
  }

  /* A negative number below -2^(LIMIT - 1) is in range if it has a fraction and
   * rounds to that. */
  if (unbiased >= (int)limit ||
      (unbiased == (int)limit - 1 &&
       (!sign || (fraction && unbiased >= (int)mantissa)))) {
    *flags |= FPSR_IOC;
    return too_large;
  }
  if (unbiased >= (int)mantissa)
    return value;

  /* The integer part and the rest, in units of the last bit of VALUE. Below 1/2
   * only whether it is 0 matters. */
  uint64_t significand = exponent ? fraction | 1ull << mantissa : 1;
  int shift =
      exponent && unbiased >= -1 ? (int)mantissa - unbiased : (int)mantissa + 2;
  uint64_t integer = significand >> shift,
           rest = significand & ((1ull << shift) - 1),
           half = 1ull << (shift - 1);
  int up = 0;

  switch (rounding) {
  case 0: /* to the nearest, halfway to the even one */
    up = rest > half || (rest == half && (integer & 1));
    break;
  case 1: /* towards +infinity */
    up = rest && !sign;
    break;
  case 2: /* towards -infinity */
    up = rest && sign;
    break;
  }
  integer += (unsigned)up;

  /* Only a negative number may reach 2^(LIMIT - 1). */
  if (integer > (1ull << (limit - 1)) - !sign) {
    *flags |= FPSR_IOC;
    return too_large;
  }
  if (rest)
    *flags |= FPSR_IXC;
  if (!integer)
    return sign;

  /* at most MANTISSA + 1, when the integer is exact all the same */
  int high = 63 - __builtin_clzll(integer);
  uint64_t digits = high <= (int)mantissa ? integer << ((int)mantissa - high)
                                          : integer >> (high - (int)mantissa);

  return sign | (uint64_t)(bias + high) << mantissa |
         (digits & ((1ull << mantissa) - 1));
}

/* frint32z, frint32x, frint64z and frint64x, of a scalar or of a vector. */
static void round_integers(uint32_t insn, struct mrun_state *s) {
  int scalar = insn >> 28 & 1;
  unsigned bits = insn >> 22 & 1 ? 64 : 32;
  unsigned limit = insn >> (scalar ? 16 : 12) & 1 ? 64 : 32;
  /* x: the rounding mode of FPCR; z: towards 0 */
  int exact = scalar ? insn >> 15 & 1 : insn >> 29 & 1;
  unsigned rounding = exact ? *s->fpcr >> 22 & 3 : 3;
  unsigned lanes = scalar ? 1 : (insn >> 30 & 1 ? 128 : 64) / bits;
  uint64_t result[2] = {0, 0};
  uint32_t flags = 0;

  for (unsigned i = 0; i < lanes; i++)
    result[i * bits / 64] |=
        round_to_integer(element(s->v[RN(insn)], i, bits), bits, limit,
                         rounding, !!(*s->fpcr & FPCR_FZ), &flags)
        << i * bits % 64;

  s->v[RD(insn)][0] = result[0];
  s->v[RD(insn)][1] = result[1];
  *s->fpsr |= flags;
}

enum mrun_result emulate_float(enum a64_kind kind, uint32_t insn,
                               struct mrun_state *s) {
  if (kind == A64_JSCVT)
    fjcvtzs(insn, s);
  else if (kind == A64_FRINTTS)
    round_integers(insn, s);
  else
    complex_arithmetic(insn, s);
  return MRUN_DONE;
}
