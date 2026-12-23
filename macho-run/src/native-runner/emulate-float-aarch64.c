/* Emulation of the instructions of JSCVT and of FCMA in single and double precision. See emulate-aarch64.h. */
#include "emulate-aarch64.h"

#define RD(insn) ((insn)&31)
#define RN(insn) ((insn) >> 5 & 31)
#define RM(insn) ((insn) >> 16 & 31)

/* float-aarch64.S: fmadd (addend + n * m) and fadd of the CPU with the rounding mode, FZ and DN of FPCR. The exception
 * bits that the operation raises are added to *FPSR. The values are in the low bits. */
uint64_t float_fma32(uint64_t addend, uint64_t n, uint64_t m, uint64_t fpcr, uint32_t* fpsr);
uint64_t float_fma64(uint64_t addend, uint64_t n, uint64_t m, uint64_t fpcr, uint32_t* fpsr);
uint64_t float_add32(uint64_t n, uint64_t m, uint64_t fpcr, uint32_t* fpsr);
uint64_t float_add64(uint64_t n, uint64_t m, uint64_t fpcr, uint32_t* fpsr);

#define FPCR_FZ (1u << 24)

/* The cumulative bits of FPSR. */
#define FPSR_IOC 1u
#define FPSR_IXC (1u << 4)
#define FPSR_IDC (1u << 7)

/* The integer part of a double modulo 2^32, as JavaScript converts a number. Z says whether that was exact: not for -0,
 * a fraction, a subnormal number, a number out of range, an infinity or a NaN. */
static void fjcvtzs(uint32_t insn, struct emu_state* s) {
  uint64_t value = s->v[RN(insn)][0], fraction = value & ((1ull << 52) - 1), magnitude = 0;
  int negative = (int)(value >> 63), exponent = (int)(value >> 52 & 0x7ff), exact = 0;
  uint32_t flags = 0;

  if (exponent == 0x7ff) {
    flags = FPSR_IOC;
  } else if (exponent == 0) {
    if (fraction && (*s->fpcr & FPCR_FZ)) {
      flags = FPSR_IDC; /* the zero is not exact: Z stays 0 */
    } else if (fraction) {
      flags = FPSR_IXC;
    } else {
      exact = !negative;
    }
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
  *s->pstate = (*s->pstate & ~0xf0000000ull) | (uint64_t)exact << 30; /* N, C and V are 0 */
}

/* Element I of BITS bits, 32 or 64. */
static uint64_t element(const uint64_t* v, unsigned i, unsigned bits) {
  return bits == 64 ? v[i] : (uint32_t)(v[i / 2] >> i % 2 * 32);
}

/* fcmla and fcadd: the elements are pairs of a real and an imaginary part. The order of the operands decides which NaN
 * the result takes, and FPNeg flips the sign of a NaN too. */
static void complex_arithmetic(uint32_t insn, struct emu_state* s) {
  unsigned bits = insn >> 22 & 1 ? 64 : 32;
  int by_element = insn >> 24 & 1, add = !by_element && (insn >> 13 & 1);
  unsigned rotation = by_element ? insn >> 13 & 3 : add ? insn >> 12 & 1 : insn >> 11 & 3;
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
        uint64_t m = element(s->v[RM(insn)], 2 * q + (part ^ 1), bits) ^ (part == rotation ? sign : 0);
        uint64_t n = element(s->v[RN(insn)], 2 * p + part, bits);

        value[part] = bits == 64 ? float_add64(n, m, *s->fpcr, &flags) : float_add32(n, m, *s->fpcr, &flags);
      } else { /* #90 and #270 take the imaginary part of n, #90 and #180 negate the real part, ... */
        unsigned n_part = rotation & 1, m_part = part ^ n_part;
        int negate = part == 0 ? rotation == 1 || rotation == 2 : rotation >= 2;
        uint64_t n = element(s->v[RN(insn)], 2 * p + n_part, bits);
        uint64_t m = element(s->v[RM(insn)], 2 * q + m_part, bits) ^ (negate ? sign : 0);

        value[part] = bits == 64 ? float_fma64(d, n, m, *s->fpcr, &flags) : float_fma32(d, n, m, *s->fpcr, &flags);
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

enum emu_result emulate_float(enum a64_kind kind, uint32_t insn, struct emu_state* s) {
  if (kind == A64_JSCVT)
    fjcvtzs(insn, s);
  else
    complex_arithmetic(insn, s);
  return EMU_DONE;
}
