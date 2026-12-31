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

/* Emulation of the instructions of FP16, FHM and of FCMA in half precision. See
 * emulate-aarch64.h.
 *
 * The arithmetic is done with integers. The magnitude of a finite number is an
 * integer times 2^-24, that of a product an integer times 2^-48, and that of a
 * sum of both fits into 82 bits. So each result is exact until round_half
 * rounds it, once. Only fmlal and fmlsl, whose result is in single precision,
 * use the FPU. */
#include "emulate-aarch64.h"

#define SIGN 0x8000u
#define QUIET 0x200u
#define INFINITE 0x7c00u
#define DEFAULT_NAN 0x7e00u
#define ONE 0x3c00u
#define ONE_AND_A_HALF 0x3e00u
#define TWO 0x4000u
#define THREE 0x4200u

enum { FPCR_FZ16 = 1 << 19, FPCR_DN = 1 << 25 };
enum {
  INVALID = 1,
  DIVISION_BY_ZERO = 2,
  OVERFLOW = 4,
  UNDERFLOW = 8,
  INEXACT = 16
}; /* bits of FPSR */

/* The first four as in FPCR and in the instructions that convert to integers.
 */
enum rounding {
  TO_NEAREST,
  TO_POSITIVE,
  TO_NEGATIVE,
  TO_ZERO,
  TO_NEAREST_AWAY
};

struct fp {
  uint32_t fpcr;
  uint32_t raised; /* exceptions */
};

typedef unsigned __int128 uint128;

/* The arithmetic of one element. */

static enum rounding rounding_mode(const struct fp *f) {
  return (enum rounding)(f->fpcr >> 22 & 3);
}

static int is_nan(uint32_t a) { return (a & ~SIGN) > INFINITE; }

static int is_signaling(uint32_t a) { return is_nan(a) && !(a & QUIET); }

static int is_infinite(uint32_t a) { return (a & ~SIGN) == INFINITE; }

static int is_zero(uint32_t a) { return !(a & ~SIGN); }

/* An operand of arithmetic: with FZ16, a subnormal number is a zero. This
 * raises no exception. A CPU without FP16, such as one of ARMv8.0, does not
 * keep the FZ16 that a program sets in FPCR, so there it has no effect. */
static uint32_t flush(const struct fp *f, uint32_t a) {
  return f->fpcr & FPCR_FZ16 && !(a & INFINITE) ? a & SIGN : a;
}

/* In units of 2^-24. An infinity is 2^40, more than any finite number. */
static uint64_t magnitude(uint32_t a) {
  uint32_t exponent = a >> 10 & 31, fraction = a & 0x3ff;

  return exponent ? (uint64_t)(fraction | 0x400) << (exponent - 1) : fraction;
}

static int64_t signed_value(uint32_t a) {
  return a & SIGN ? -(int64_t)magnitude(a) : (int64_t)magnitude(a);
}

/* The number of the highest bit that is set. VALUE is not 0. */
static int top_bit(uint128 value) {
  uint64_t high = (uint64_t)(value >> 64);

  return high ? 127 - __builtin_clzll(high)
              : 63 - __builtin_clzll((uint64_t)value);
}

/* VALUE / 2^SHIFT as an integer. */
static uint128 shift_and_round(uint128 value, int shift, enum rounding mode,
                               uint32_t sign, int *inexact) {
  uint128 result = value >> shift, rest = value - (result << shift),
          half = shift ? (uint128)1 << (shift - 1) : 0;
  int up = 0;

  *inexact = rest != 0;
  if (rest)
    switch (mode) {
    case TO_NEAREST:
      up = rest > half || (rest == half && result & 1);
      break;
    case TO_POSITIVE:
      up = !sign;
      break;
    case TO_NEGATIVE:
      up = sign != 0;
      break;
    case TO_ZERO:
      break;
    case TO_NEAREST_AWAY:
      up = rest >= half;
      break;
    }
  return result + (unsigned)up;
}

/* VALUE * 2^EXPONENT with the sign bit SIGN_BIT. */
static uint32_t round_half(struct fp *f, uint32_t sign_bit, uint128 value,
                           int exponent) {
  enum rounding mode = rounding_mode(f);
  uint32_t result;
  int scale, shift, inexact = 0, tiny;

  if (!value)
    return sign_bit;

  scale = top_bit(value) + exponent;
  tiny = scale < -14;
  if (tiny && f->fpcr & FPCR_FZ16) {
    f->raised |= UNDERFLOW;
    return sign_bit;
  }

  if (scale <= 15) {
    if (tiny)
      scale = -14;
    /* from the lowest bit of VALUE to that of the result */
    shift = scale - 10 - exponent;
    value = shift > 0 ? shift_and_round(value, shift, mode, sign_bit, &inexact)
                      : value << -shift;
    /* The leading 1 of a normal number adds 1 to the exponent, and so does a
     * carry. */
    result = ((uint32_t)(scale + 14) << 10) + (uint32_t)value;
  } else {
    result = INFINITE;
  }

  if (inexact)
    f->raised |= tiny ? UNDERFLOW | INEXACT : INEXACT;
  if (result >= INFINITE) {
    f->raised |= OVERFLOW | INEXACT;
    result =
        mode == TO_NEAREST || mode == (sign_bit ? TO_NEGATIVE : TO_POSITIVE)
            ? INFINITE
            : INFINITE - 1;
  }
  return sign_bit | result;
}

static uint32_t invalid(struct fp *f) {
  f->raised |= INVALID;
  return DEFAULT_NAN;
}

/* Whether an operand is a NaN: *RESULT is the first signaling one or else the
 * first one. */
static int propagate_nan(struct fp *f, uint32_t a, uint32_t b, uint32_t c,
                         uint32_t *result) {
  uint32_t nan = is_signaling(a)   ? a
                 : is_signaling(b) ? b
                 : is_signaling(c) ? c
                 : is_nan(a)       ? a
                 : is_nan(b)       ? b
                                   : c;

  if (!is_nan(nan))
    return 0;
  if (is_signaling(nan))
    f->raised |= INVALID;
  *result = f->fpcr & FPCR_DN ? DEFAULT_NAN : nan | QUIET;
  return 1;
}

/* (ADDEND + A * B) * 2^SCALE, rounded once. Addition is the case of B = 1. */
static uint32_t multiply_add(struct fp *f, uint32_t addend, uint32_t a,
                             uint32_t b, int scale) {
  uint32_t sign = (a ^ b) & SIGN, result;
  __int128 sum;

  addend = flush(f, addend), a = flush(f, a), b = flush(f, b);
  if ((is_infinite(a) && is_zero(b)) || (is_zero(a) && is_infinite(b)))
    if (!is_signaling(addend))
      return invalid(f);
  if (propagate_nan(f, addend, a, b, &result))
    return result;

  if (is_infinite(a) || is_infinite(b))
    return is_infinite(addend) && (addend & SIGN) != sign ? invalid(f)
                                                          : sign | INFINITE;
  if (is_infinite(addend))
    return addend;

  sum = (__int128)signed_value(addend) * (1 << 24) +
        (__int128)signed_value(a) * signed_value(b);
  if (!sum) {
    if (is_zero(addend) && (addend & SIGN) == sign)
      return sign;
    return rounding_mode(f) == TO_NEGATIVE ? SIGN : 0;
  }
  return sum < 0 ? round_half(f, SIGN, (uint128)-sum, scale - 48)
                 : round_half(f, 0, (uint128)sum, scale - 48);
}

/* fmulx, frecps, frsqrts: infinity times 0 is not invalid but has the result
 * SPECIAL. */
static uint32_t multiply_add_special(struct fp *f, uint32_t addend, uint32_t a,
                                     uint32_t b, int scale, uint32_t special) {
  uint32_t x = flush(f, a), y = flush(f, b);

  if ((is_infinite(x) && is_zero(y)) || (is_zero(x) && is_infinite(y)))
    return special;
  return multiply_add(f, addend, a, b, scale);
}

static uint32_t divide(struct fp *f, uint32_t a, uint32_t b) {
  uint32_t sign = (a ^ b) & SIGN, result;
  uint64_t dividend, divisor, quotient;
  int exponent;

  a = flush(f, a), b = flush(f, b);
  if (propagate_nan(f, a, b, 0, &result))
    return result;
  if ((is_infinite(a) && is_infinite(b)) || (is_zero(a) && is_zero(b)))
    return invalid(f);
  if (is_infinite(a))
    return sign | INFINITE;
  if (is_zero(a) || is_infinite(b))
    return sign;
  if (is_zero(b)) {
    f->raised |= DIVISION_BY_ZERO;
    return sign | INFINITE;
  }

  /* Without the zeros at their end, both have at most 11 bits. The lowest bit
   * of the value to round says that there is a rest. */
  dividend = magnitude(a), divisor = magnitude(b);
  exponent = __builtin_ctzll(dividend) - __builtin_ctzll(divisor) - 41;
  dividend = dividend >> __builtin_ctzll(dividend) << 40;
  divisor >>= __builtin_ctzll(divisor);
  quotient = dividend / divisor;
  return round_half(f, sign, quotient << 1 | (quotient * divisor != dividend),
                    exponent);
}

static uint32_t square_root(struct fp *f, uint32_t a) {
  uint32_t result;
  uint64_t square, root = 0;

  a = flush(f, a);
  if (propagate_nan(f, a, 0, 0, &result))
    return result;
  if (is_zero(a) || a == INFINITE)
    return a;
  if (a & SIGN)
    return invalid(f);

  square = magnitude(a) << 24;
  for (uint64_t bit = 1ull << 31; bit; bit >>= 1)
    if ((root | bit) * (root | bit) <= square)
      root |= bit;
  return round_half(f, 0, root << 1 | (root * root != square), -25);
}

/* OP: 1 for the maximum, -1 for the minimum. */
static uint32_t maximum(struct fp *f, uint32_t a, uint32_t b, int op) {
  uint32_t result;

  a = flush(f, a), b = flush(f, b);
  if (propagate_nan(f, a, b, 0, &result))
    return result;
  if (is_zero(a) && is_zero(b))
    return op > 0 ? a & b : a | b;
  return signed_value(a) * op > signed_value(b) * op ? a : b;
}

/* The same, but a number wins against a quiet NaN. */
static uint32_t maximum_number(struct fp *f, uint32_t a, uint32_t b, int op) {
  int a_quiet = is_nan(a) && !is_signaling(a),
      b_quiet = is_nan(b) && !is_signaling(b);
  uint32_t loses = op > 0 ? SIGN | INFINITE : INFINITE;

  if (a_quiet != b_quiet) {
    if (a_quiet)
      a = loses;
    else
      b = loses;
  }
  return maximum(f, a, b, op);
}

enum {
  LESS = 8,
  EQUAL = 6,
  GREATER = 2,
  UNORDERED = 3
}; /* as N, Z, C and V in bits 3 to 0 */

/* A quiet NaN is invalid only if SIGNAL_QUIET. */
static unsigned compare(struct fp *f, uint32_t a, uint32_t b,
                        int signal_quiet) {
  int64_t x = signed_value(flush(f, a)), y = signed_value(flush(f, b));

  if (is_nan(a) || is_nan(b)) {
    if (signal_quiet || is_signaling(a) || is_signaling(b))
      f->raised |= INVALID;
    return UNORDERED;
  }
  return x < y ? LESS : x > y ? GREATER : EQUAL;
}

static uint32_t reciprocal_estimate(struct fp *f, uint32_t a) {
  uint32_t sign = a & SIGN, result;
  uint64_t m;
  int top;

  a = flush(f, a);
  if (propagate_nan(f, a, 0, 0, &result))
    return result;
  if (is_infinite(a))
    return sign;
  if (is_zero(a)) {
    f->raised |= DIVISION_BY_ZERO;
    return sign | INFINITE;
  }

  /* The table of the architecture: from the highest 9 bits to 9 bits. The
   * estimate is exact in half precision unless it overflows or is flushed to
   * zero. */
  m = magnitude(a);
  top = top_bit(m);
  m = m << 8 >> top;
  return round_half(f, sign, ((1u << 19) / ((uint32_t)m * 2 + 1) + 1) / 2,
                    15 - top);
}

static uint32_t reciprocal_root_estimate(struct fp *f, uint32_t a) {
  uint32_t result, m, b = 512;
  int exponent;

  a = flush(f, a);
  if (propagate_nan(f, a, 0, 0, &result))
    return result;
  if (is_zero(a)) {
    f->raised |= DIVISION_BY_ZERO;
    return a | INFINITE;
  }
  if (a & SIGN)
    return invalid(f);
  if (is_infinite(a))
    return 0;

  /* The table of the architecture. An odd biased exponent has only 8 bits of
   * the number in the index. */
  exponent = top_bit(magnitude(a)) - 9;
  m = (uint32_t)(magnitude(a) << 8 >> (exponent + 9)) | 1;
  if (!(exponent & 1))
    m *= 2;
  while (m * (b + 1) * (b + 1) < 1u << 28)
    b++;
  return round_half(f, 0, (b + 1) / 2, (44 - exponent) / 2 - 23);
}

static uint32_t reciprocal_exponent(struct fp *f, uint32_t a) {
  uint32_t result;

  if (propagate_nan(f, a, 0, 0, &result))
    return result;
  return (a & SIGN) | (a & INFINITE ? ~a & INFINITE : 30u << 10);
}

/* frint*. Only frintx raises INEXACT. */
static uint32_t round_to_integral(struct fp *f, uint32_t a, enum rounding mode,
                                  int raise_inexact) {
  uint32_t result;
  uint128 value;
  int inexact;

  a = flush(f, a);
  if (propagate_nan(f, a, 0, 0, &result))
    return result;
  if (is_infinite(a))
    return a;

  value = shift_and_round(magnitude(a), 24, mode, a & SIGN, &inexact);
  if (inexact && raise_inexact)
    f->raised |= INEXACT;
  return round_half(f, a & SIGN, value, 0);
}

/* A * 2^FBITS as an integer of BITS bits. */
static uint64_t to_integer(struct fp *f, uint32_t a, unsigned fbits,
                           enum rounding mode, unsigned is_unsigned,
                           unsigned bits) {
  uint64_t limit = ~0ull >> (64 - bits);
  uint128 value;
  int inexact;

  a = flush(f, a);
  if (is_nan(a)) {
    f->raised |= INVALID;
    return 0;
  }

  if (is_unsigned)
    limit = a & SIGN ? 0 : limit;
  else
    limit = a & SIGN ? (limit >> 1) + 1 : limit >> 1;
  value = shift_and_round((uint128)magnitude(a) << fbits, 24, mode, a & SIGN,
                          &inexact);
  if (is_infinite(a) || value > limit) {
    f->raised |= INVALID;
    value = limit;
  } else if (inexact) {
    f->raised |= INEXACT;
  }
  return (a & SIGN ? -(uint64_t)value : (uint64_t)value) & ~0ull >> (64 - bits);
}

/* VALUE / 2^FBITS, for the lowest BITS bits of VALUE. */
static uint32_t from_integer(struct fp *f, uint64_t value, unsigned fbits,
                             unsigned is_unsigned, unsigned bits) {
  uint32_t sign = !is_unsigned && value >> (bits - 1) & 1 ? SIGN : 0;

  value <<= 64 - bits;
  value = sign ? -value >> (64 - bits) : value >> (64 - bits);
  return round_half(f, sign, value, -(int)fbits);
}

/* fmov of an immediate. */
static uint32_t expand_immediate(unsigned imm8) {
  return (imm8 & 0x80) << 8 | (imm8 & 0x40 ? 0x3000 : 0x4000) |
         (imm8 & 0x3f) << 6;
}

/* The operations with two operands. OP_MLA and OP_MLS also use the old value of
 * the result. */
enum operation {
  OP_NONE,
  OP_ADD,
  OP_SUB,
  OP_ABD,
  OP_MUL,
  OP_NMUL,
  OP_MULX,
  OP_DIV,
  OP_MLA,
  OP_MLS,
  OP_MAX,
  OP_MIN,
  OP_MAXNM,
  OP_MINNM,
  OP_RECPS,
  OP_RSQRTS,
  OP_CMEQ,
  OP_CMGE,
  OP_CMGT,
  OP_CMLE,
  OP_CMLT,
  OP_ACGE,
  OP_ACGT
};

static uint32_t operate(struct fp *f, enum operation op, uint32_t d, uint32_t a,
                        uint32_t b) {
  uint32_t product_zero = (a ^ b) & SIGN; /* an addend that changes nothing */
  unsigned order;

  switch (op) {
  case OP_ADD:
    return multiply_add(f, a, b, ONE, 0);
  case OP_SUB: /* a NaN keeps its sign */
    return multiply_add(f, a, is_nan(b) ? b : b ^ SIGN, ONE, 0);
  case OP_ABD:
    return operate(f, OP_SUB, d, a, b) & ~SIGN;
  case OP_MUL:
    return multiply_add(f, product_zero, a, b, 0);
  case OP_NMUL:
    return operate(f, OP_MUL, d, a, b) ^ SIGN;
  case OP_MULX:
    return multiply_add_special(f, product_zero, a, b, 0, product_zero | TWO);
  case OP_DIV:
    return divide(f, a, b);
  case OP_MLA:
    return multiply_add(f, d, a, b, 0);
  case OP_MLS:
    return multiply_add(f, d, a ^ SIGN, b, 0);
  case OP_MAX:
  case OP_MIN:
    return maximum(f, a, b, op == OP_MAX ? 1 : -1);
  case OP_MAXNM:
  case OP_MINNM:
    return maximum_number(f, a, b, op == OP_MAXNM ? 1 : -1);
  case OP_RECPS:
    return multiply_add_special(f, TWO, a ^ SIGN, b, 0, TWO);
  case OP_RSQRTS:
    return multiply_add_special(f, THREE, a ^ SIGN, b, -1, ONE_AND_A_HALF);
  case OP_CMEQ:
    return compare(f, a, b, 0) == EQUAL ? 0xffff : 0;
  case OP_CMGE:
    order = compare(f, a, b, 1);
    return order == GREATER || order == EQUAL ? 0xffff : 0;
  case OP_CMGT:
    return compare(f, a, b, 1) == GREATER ? 0xffff : 0;
  case OP_ACGE:
    return operate(f, OP_CMGE, d, a & ~SIGN, b & ~SIGN);
  case OP_ACGT:
    return operate(f, OP_CMGT, d, a & ~SIGN, b & ~SIGN);
  case OP_CMLE:
    return operate(f, OP_CMGE, d, b, a);
  case OP_CMLT:
    return operate(f, OP_CMGT, d, b, a);
  case OP_NONE:
    break;
  }
  return 0;
}

/* The instructions. */

static uint32_t element(const uint64_t *v, unsigned i) {
  return (uint32_t)(v[i / 4] >> i % 4 * 16) & 0xffff;
}

/* V must be 0 there. */
static void set_element(uint64_t *v, unsigned i, uint32_t value) {
  v[i / 4] |= (uint64_t)value << i % 4 * 16;
}

/* The rest of the register is cleared. */
static void set_scalar(struct mrun_state *s, uint32_t insn, uint32_t value) {
  s->v[RD(insn)][0] = value;
  s->v[RD(insn)][1] = 0;
}

static unsigned get_nzcv(const struct mrun_state *s) {
  return (unsigned)(*s->pstate >> 28) & 15;
}

static void set_nzcv(struct mrun_state *s, unsigned nzcv) {
  *s->pstate = (*s->pstate & ~0xf0000000ull) | (uint64_t)nzcv << 28;
}

static int condition_holds(const struct mrun_state *s, unsigned condition) {
  unsigned nzcv = get_nzcv(s), n = nzcv >> 3, z = nzcv >> 2 & 1,
           c = nzcv >> 1 & 1, v = nzcv & 1;
  unsigned holds[] = {z, c, n, v, c && !z, n == v, n == v && !z, 1};

  return condition == 15 || holds[condition >> 1] != (condition & 1);
}

/* scvtf, ucvtf, fcvt* and fmov with a general register. */
static void convert_scalar(struct fp *f, uint32_t insn, struct mrun_state *s) {
  unsigned bits = insn >> 31 ? 64 : 32, opcode = insn >> 16 & 7,
           is_unsigned = opcode & 1, rn = RN(insn), rd = RD(insn);
  unsigned fbits = insn >> 21 & 1 ? 0 : 64 - (insn >> 10 & 63);
  uint32_t a = element(s->v[rn], 0);
  uint64_t x = rn == 31 ? 0 : s->x[rn];

  switch (opcode >> 1) {
  case 0:
    x = to_integer(f, a, fbits, (enum rounding)(insn >> 19 & 3), is_unsigned,
                   bits);
    break;
  case 1:
    set_scalar(s, insn, from_integer(f, x, fbits, is_unsigned, bits));
    return;
  case 2:
    x = to_integer(f, a, fbits, TO_NEAREST_AWAY, is_unsigned, bits);
    break;
  default: /* fmov */
    if (opcode & 1) {
      set_scalar(s, insn, (uint32_t)x & 0xffff);
      return;
    }
    x = a;
    break;
  }

  if (rd != 31)
    s->x[rd] = x;
}

static uint32_t one_operand(struct fp *f, unsigned opcode, uint32_t a) {
  switch (opcode) {
  case 0: /* fmov */
    return a;
  case 1:
    return a & ~SIGN;
  case 2:
    return a ^ SIGN;
  case 3:
    return square_root(f, a);
  case 14: /* frintx */
  case 15: /* frinti */
    return round_to_integral(f, a, rounding_mode(f), opcode == 14);
  default: /* frintn, p, m, z, a */
    return round_to_integral(f, a, (enum rounding)(opcode - 8), 0);
  }
}

static void scalar(struct fp *f, uint32_t insn, struct mrun_state *s) {
  static const unsigned char operations[] = {/* by bits 15 to 12 */
                                             OP_MUL,   OP_DIV,   OP_ADD,
                                             OP_SUB,   OP_MAX,   OP_MIN,
                                             OP_MAXNM, OP_MINNM, OP_NMUL};
  uint32_t a = element(s->v[RN(insn)], 0), b = element(s->v[RM(insn)], 0);

  if (insn >> 24 & 1) { /* fmadd, fmsub, fnmadd, fnmsub */
    uint32_t negate_addend = insn >> 21 & 1,
             negate_product = negate_addend ^ (insn >> 15 & 1);

    a ^= negate_product << 15;
    set_scalar(s, insn,
               multiply_add(f, element(s->v[RA(insn)], 0) ^ negate_addend << 15,
                            a, b, 0));
    return;
  }
  if (!(insn >> 21 & 1)) {
    convert_scalar(f, insn, s);
    return;
  }

  switch (insn >> 10 & 3) {
  case 1: /* fccmp, fccmpe */
    set_nzcv(s, condition_holds(s, insn >> 12 & 15)
                    ? compare(f, a, b, insn >> 4 & 1)
                    : insn & 15);
    return;
  case 2:
    set_scalar(
        s, insn,
        operate(f, (enum operation)operations[insn >> 12 & 15], 0, a, b));
    return;
  case 3: /* fcsel */
    set_scalar(s, insn, condition_holds(s, insn >> 12 & 15) ? a : b);
    return;
  default:
    break;
  }

  if (insn >> 12 & 1)
    set_scalar(s, insn, expand_immediate(insn >> 13 & 255));
  else if (insn >> 13 & 1) /* fcmp, fcmpe: bit 3 for the comparison with 0 */
    set_nzcv(s, compare(f, a, insn >> 3 & 1 ? 0 : b, insn >> 4 & 1));
  else if (insn >> 14 & 1)
    set_scalar(s, insn, one_operand(f, insn >> 15 & 63, a));
  else
    convert_scalar(f, insn, s);
}

/* The vector instructions and the scalar ones with the same opcodes. */

/* Bits 28 and 30. */
static unsigned elements(uint32_t insn) {
  return insn >> 28 & 1 ? 1 : insn >> 30 & 1 ? 8 : 4;
}

static void three_same(struct fp *f, uint32_t insn, struct mrun_state *s,
                       uint64_t *result) {
  /* by U, a (bit 23) and bits 13 to 11 */
  static const unsigned char operations[] = {
      OP_MAXNM, OP_MLA,  OP_ADD, OP_MULX, OP_CMEQ, OP_NONE, OP_MAX, OP_RECPS,
      OP_MINNM, OP_MLS,  OP_SUB, OP_NONE, OP_NONE, OP_NONE, OP_MIN, OP_RSQRTS,
      OP_MAXNM, OP_NONE, OP_ADD, OP_MUL,  OP_CMGE, OP_ACGE, OP_MAX, OP_DIV,
      OP_MINNM, OP_NONE, OP_ABD, OP_NONE, OP_CMGT, OP_ACGT, OP_MIN, OP_NONE};
  const uint64_t *n = s->v[RN(insn)], *m = s->v[RM(insn)], *d = s->v[RD(insn)];
  enum operation op =
      (enum operation)operations[(insn >> 29 & 1) << 4 | (insn >> 23 & 1) << 3 |
                                 (insn >> 11 & 7)];
  int pairwise =
      insn >> 29 & 1 && (op == OP_ADD || (op >= OP_MAX && op <= OP_MINNM));
  unsigned count = elements(insn);

  for (unsigned i = 0; i < count; i++)
    if (pairwise) {
      const uint64_t *pairs = i < count / 2 ? n : m;

      set_element(result, i,
                  operate(f, op, 0, element(pairs, 2 * i % count),
                          element(pairs, 2 * i % count + 1)));
    } else {
      set_element(result, i,
                  operate(f, op, element(d, i), element(n, i), element(m, i)));
    }
}

static void by_element(struct fp *f, uint32_t insn, struct mrun_state *s,
                       uint64_t *result) {
  /* by bits 15 and 14 */
  static const unsigned char operations[] = {OP_MLA, OP_MLS, OP_MUL};
  const uint64_t *n = s->v[RN(insn)], *d = s->v[RD(insn)];
  uint32_t b =
      element(s->v[insn >> 16 & 15], (insn >> 11 & 1) << 2 | (insn >> 20 & 3));
  enum operation op =
      insn >> 29 & 1 ? OP_MULX : (enum operation)operations[insn >> 14 & 3];

  for (unsigned i = 0; i < elements(insn); i++)
    set_element(result, i, operate(f, op, element(d, i), element(n, i), b));
}

static uint32_t two_misc(struct fp *f, uint32_t insn, uint32_t a) {
  unsigned opcode = insn >> 12 & 31, is_unsigned = insn >> 29 & 1,
           high = insn >> 23 & 1;

  switch (opcode) {
  case 0x0c:
    return operate(f, is_unsigned ? OP_CMGE : OP_CMGT, 0, a, 0);
  case 0x0d:
    return operate(f, is_unsigned ? OP_CMLE : OP_CMEQ, 0, a, 0);
  case 0x0e:
    return operate(f, OP_CMLT, 0, a, 0);
  case 0x0f:
    return is_unsigned ? a ^ SIGN : a & ~SIGN;
  case 0x18: /* frintn, frintp, frinta */
    return round_to_integral(f, a,
                             is_unsigned ? TO_NEAREST_AWAY
                             : high      ? TO_POSITIVE
                                         : TO_NEAREST,
                             0);
  case 0x19: /* frintm, frintz, frintx, frinti */
    if (is_unsigned)
      return round_to_integral(f, a, rounding_mode(f), !high);
    return round_to_integral(f, a, high ? TO_ZERO : TO_NEGATIVE, 0);
  case 0x1a: /* fcvtn, fcvtp */
  case 0x1b: /* fcvtm, fcvtz */
    return (uint32_t)to_integer(
        f, a, 0, (enum rounding)((opcode & 1) << 1 | high), is_unsigned, 16);
  case 0x1c:
    return (uint32_t)to_integer(f, a, 0, TO_NEAREST_AWAY, is_unsigned, 16);
  case 0x1d:
    if (!high)
      return from_integer(f, a, 0, is_unsigned, 16);
    return is_unsigned ? reciprocal_root_estimate(f, a)
                       : reciprocal_estimate(f, a);
  default: /* 0x1f */
    return is_unsigned ? square_root(f, a) : reciprocal_exponent(f, a);
  }
}

/* f*v and the scalar f*p: pairs, pairs of the results and so on until one
 * element is left. */
static void across(struct fp *f, uint32_t insn, struct mrun_state *s,
                   uint64_t *result) {
  unsigned opcode = insn >> 12 & 31, high = insn >> 23 & 1,
           count = insn >> 28 & 1 ? 2 : elements(insn);
  enum operation op = opcode == 0x0d   ? OP_ADD
                      : opcode == 0x0c ? (high ? OP_MINNM : OP_MAXNM)
                      : high           ? OP_MIN
                                       : OP_MAX;
  uint32_t values[8];

  for (unsigned i = 0; i < count; i++)
    values[i] = element(s->v[RN(insn)], i);
  while (count /= 2)
    for (unsigned i = 0; i < count; i++)
      values[i] = operate(f, op, 0, values[2 * i], values[2 * i + 1]);
  result[0] = values[0];
}

static void vector(struct fp *f, uint32_t insn, struct mrun_state *s) {
  const uint64_t *n = s->v[RN(insn)];
  uint64_t result[2] = {0, 0};
  unsigned count = elements(insn), fbits = 32 - (insn >> 16 & 31);
  unsigned is_unsigned = insn >> 29 & 1;

  if (insn >> 24 & 1) {
    if (!(insn >> 10 & 1))
      by_element(f, insn, s, result);
    else if (!(insn >> 19 & 15))
      for (unsigned i = 0; i < count; i++)
        set_element(result, i,
                    expand_immediate((insn >> 16 & 7) << 5 | (insn >> 5 & 31)));
    else if (insn >> 11 & 1) /* fcvtzs, fcvtzu */
      for (unsigned i = 0; i < count; i++)
        set_element(result, i,
                    (uint32_t)to_integer(f, element(n, i), fbits, TO_ZERO,
                                         is_unsigned, 16));
    else /* scvtf, ucvtf */
      for (unsigned i = 0; i < count; i++)
        set_element(result, i,
                    from_integer(f, element(n, i), fbits, is_unsigned, 16));
  } else if (insn >> 10 & 1) {
    three_same(f, insn, s, result);
  } else if (insn >> 19 & 1) {
    for (unsigned i = 0; i < count; i++)
      set_element(result, i, two_misc(f, insn, element(n, i)));
  } else {
    across(f, insn, s, result);
  }

  s->v[RD(insn)][0] = result[0];
  s->v[RD(insn)][1] = result[1];
}

/* Half to single precision. This is exact, and a signaling NaN stays one: the
 * fused operation deals with it. */
static uint32_t widen(uint32_t a) {
  uint32_t sign = (a & SIGN) << 16, value;
  int top;

  if (is_zero(a))
    return sign;
  if ((a & INFINITE) == INFINITE)
    return sign | 0x7f800000 | (a & 0x3ff) << 13;

  top = top_bit(magnitude(a));
  value = (uint32_t)(magnitude(a) << 23 >> top);
  return sign | (uint32_t)(top - 24 + 127) << 23 | (value & 0x7fffff);
}

/* fmlal, fmlsl from the lower half of the vectors, fmlal2, fmlsl2 from the
 * upper half. */
static void multiply_add_long(struct fp *f, uint32_t insn,
                              struct mrun_state *s) {
  const uint64_t *n = s->v[RN(insn)], *d = s->v[RD(insn)];
  int is_by_element = insn >> 24 & 1;
  const uint64_t *m = s->v[is_by_element ? insn >> 16 & 15 : RM(insn)];
  uint32_t negate = insn >> (is_by_element ? 14 : 23) & 1 ? SIGN : 0;
  unsigned words = insn >> 30 & 1 ? 4 : 2, first = insn >> 29 & 1 ? words : 0;
  unsigned index = (insn >> 11 & 1) << 2 | (insn >> 20 & 3);
  uint64_t result[2] = {0, 0};

  for (unsigned i = 0; i < words; i++) {
    uint32_t a = flush(f, element(n, first + i)) ^ negate,
             b = flush(f, element(m, is_by_element ? index : first + i));
    uint64_t sum = float_fma32((uint32_t)(d[i / 2] >> i % 2 * 32), widen(a),
                               widen(b), f->fpcr, &f->raised);

    result[i / 2] |= sum << i % 2 * 32;
  }

  s->v[RD(insn)][0] = result[0];
  s->v[RD(insn)][1] = result[1];
}

/* fcmla and fcadd: the elements are pairs of a real and an imaginary part. As
 * in emulate-float-aarch64.c, a negated factor or addend changes its sign even
 * if it is a NaN. */
static void complex_arithmetic(struct fp *f, uint32_t insn,
                               struct mrun_state *s) {
  const uint64_t *n = s->v[RN(insn)], *m = s->v[RM(insn)], *d = s->v[RD(insn)];
  int is_by_element = insn >> 24 & 1, is_add = !is_by_element && insn >> 13 & 1;
  /* times 90 degrees */
  unsigned rotation = is_by_element ? insn >> 13 & 3
                      : is_add      ? insn >> 12 & 1
                                    : insn >> 11 & 3;
  unsigned index = (insn >> 11 & 1) << 1 | (insn >> 21 & 1);
  uint64_t result[2] = {0, 0};

  for (unsigned i = 0; i < elements(insn); i++) {
    unsigned part = i & 1, m_pair = is_by_element ? 2 * index : i - part;
    uint32_t value;

    if (is_add) { /* #90 adds i * m, #270 subtracts it */
      value = operate(f, OP_ADD, 0, element(n, i),
                      element(m, i ^ 1) ^ (part == rotation ? SIGN : 0));
    } else { /* the real or the imaginary part of n, times m rotated */
      unsigned n_part = rotation & 1;
      int is_negative = part ? rotation >= 2 : rotation == 1 || rotation == 2;

      value = multiply_add(
          f, element(d, i), element(n, i - part + n_part),
          element(m, m_pair + (part ^ n_part)) ^ (is_negative ? SIGN : 0), 0);
    }
    set_element(result, i, value);
  }

  s->v[RD(insn)][0] = result[0];
  s->v[RD(insn)][1] = result[1];
}

enum mrun_result emulate_half(enum a64_kind kind, uint32_t insn,
                              struct mrun_state *s) {
  struct fp f = {*s->fpcr, 0};

  if (kind == A64_FCMA)
    complex_arithmetic(&f, insn, s);
  else if (kind == A64_FHM)
    multiply_add_long(&f, insn, s);
  /* bit 30 is 0, bits 28 to 25 are 1: not the vector instructions */
  else if ((insn >> 25 & 0x3f) == 0x0f)
    scalar(&f, insn, s);
  else
    vector(&f, insn, s);

  *s->fpsr |= f.raised;
  return MRUN_DONE;
}
