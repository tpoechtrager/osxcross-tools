/* Emulation of FlagM, FlagM2, SB, the PSTATE bits DIT and SSBS, dc cvap and cvadp and SPECRES. See
 * emulate-aarch64.h. */
#include "emulate-aarch64.h"

enum { NZCV_Z = 4, NZCV_C = 2, NZCV_V = 1 };

static uint64_t reg(const struct emu_state* s, unsigned r) {
  return r == 31 ? 0 : s->x[r];
}

static void set_nzcv(struct emu_state* s, unsigned nzcv) {
  *s->pstate = (*s->pstate & ~0xf0000000ull) | (uint64_t)nzcv << 28;
}

static void flag_manipulation(uint32_t insn, struct emu_state* s) {
  unsigned nzcv = *s->pstate >> 28 & 15;
  int z = !!(nzcv & NZCV_Z), c = !!(nzcv & NZCV_C), v = !!(nzcv & NZCV_V);

  if (insn == 0xd500401f) { /* cfinv */
    nzcv ^= NZCV_C;
  } else if (insn == 0xd500405f) { /* axflag */
    nzcv = (z | v) << 2 | (c & !v) << 1;
  } else if (insn == 0xd500403f) { /* xaflag */
    nzcv = ((!c) & (!z)) << 3 | (z & c) << 2 | (c | z) << 1 | ((!c) & z);
  } else if (insn >> 29 & 4) { /* rmif: four bits of a register, from bit `shift` on, into the flags of the mask */
    unsigned shift = insn >> 15 & 63, mask = insn & 15;
    uint64_t value = reg(s, RN(insn));
    unsigned bits = (unsigned)(value >> shift | value << (-shift & 63)) & 15;

    nzcv = (nzcv & ~mask) | (bits & mask);
  } else { /* setf8 and setf16: N, Z and V as after an addition of bytes or halfwords */
    unsigned width = insn >> 14 & 1 ? 16 : 8;
    uint32_t value = (uint32_t)reg(s, RN(insn));
    unsigned sign = value >> (width - 1) & 1;

    nzcv = sign << 3 | !(value & ((1u << width) - 1)) << 2 | (c << 1) | (sign ^ (value >> width & 1));
  }

  set_nzcv(s, nzcv);
}

/* The bits of PSTATE that a CPU without DIT or SSBS does not have. A program reads back what it has written: nothing else
 * depends on them. */
static enum emu_result pstate_bit(enum a64_kind kind, uint32_t insn, struct emu_state* s) {
  uint32_t bit = kind == A64_DIT ? 1u << 24 : 1u << 12; /* as in PSTATE and in the register of mrs */

  if (!s->bits)
    return EMU_UNKNOWN;

  if (insn >> 28 == 0xd && !(insn >> 20 & 1)) { /* msr with an immediate */
    *s->bits = (*s->bits & ~bit) | (insn >> 8 & 1 ? bit : 0);
  } else if (insn >> 21 & 1) { /* mrs */
    if (RD(insn) != 31)
      s->x[RD(insn)] = *s->bits & bit;
  } else {
    *s->bits = (*s->bits & ~bit) | ((uint32_t)reg(s, RD(insn)) & bit);
  }

  return EMU_DONE;
}

enum emu_result emulate_system(enum a64_kind kind, uint32_t insn, struct emu_state* s) {
  switch (kind) {
    case A64_FLAGM:
    case A64_FLAGM2:
      flag_manipulation(insn, s);
      return EMU_DONE;
    case A64_SB:
    case A64_SPECRES: /* a CPU without them has nothing to restrict predictions with: a barrier */
      __asm__ volatile("dsb sy\n\tisb" ::: "memory");
      return EMU_DONE;
    case A64_DIT:
    case A64_SSBS:
      return pstate_bit(kind, insn, s);
    case A64_DPB: /* dc cvap and cvadp: cvac, which faults on the same addresses */
    case A64_DPB2:
      return access_clean(reg(s, RD(insn))) == ACCESS_FAULT ? EMU_FAULT : EMU_DONE;
    default:
      return EMU_UNKNOWN;
  }
}
