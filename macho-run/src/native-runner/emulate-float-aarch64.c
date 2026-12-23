/* Emulation of the instructions of JSCVT and of FCMA in single and double precision. See emulate-aarch64.h. */
#include "emulate-aarch64.h"

#define RD(insn) ((insn)&31)
#define RN(insn) ((insn) >> 5 & 31)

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

enum emu_result emulate_float(enum a64_kind kind, uint32_t insn, struct emu_state* s) {
  if (kind != A64_JSCVT)
    return EMU_UNKNOWN;
  fjcvtzs(insn, s);
  return EMU_DONE;
}
