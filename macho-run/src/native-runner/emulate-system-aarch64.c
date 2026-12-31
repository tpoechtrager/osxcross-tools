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

/* Emulation of FlagM, FlagM2, SB, the PSTATE bits DIT and SSBS, dc cvap and
 * cvadp, SPECRES, LOR and pointer authentication. See emulate-aarch64.h. */
#include "emulate-aarch64.h"

enum { NZCV_Z = 4, NZCV_C = 2, NZCV_V = 1 };

static uint64_t reg(const struct mrun_state *s, unsigned r) {
  return r == 31 ? 0 : s->x[r];
}

static void set_nzcv(struct mrun_state *s, unsigned nzcv) {
  *s->pstate = (*s->pstate & ~0xf0000000ull) | (uint64_t)nzcv << 28;
}

static void flag_manipulation(uint32_t insn, struct mrun_state *s) {
  unsigned nzcv = *s->pstate >> 28 & 15;
  int z = !!(nzcv & NZCV_Z), c = !!(nzcv & NZCV_C), v = !!(nzcv & NZCV_V);

  if (insn == 0xd500401f) { /* cfinv */
    nzcv ^= NZCV_C;
  } else if (insn == 0xd500405f) { /* axflag */
    nzcv = (z | v) << 2 | (c & !v) << 1;
  } else if (insn == 0xd500403f) { /* xaflag */
    nzcv = ((!c) & (!z)) << 3 | (z & c) << 2 | (c | z) << 1 | ((!c) & z);
  } else if (insn >> 29 & 4) {
    /* rmif: four bits of a register, from bit `shift` on, into the flags of the
     * mask */
    unsigned shift = insn >> 15 & 63, mask = insn & 15;
    uint64_t value = reg(s, RN(insn));
    unsigned bits = (unsigned)(value >> shift | value << (-shift & 63)) & 15;

    nzcv = (nzcv & ~mask) | (bits & mask);
  } else {
    /* setf8 and setf16: N, Z and V as after an addition of bytes or halfwords
     */
    unsigned width = insn >> 14 & 1 ? 16 : 8;
    uint32_t value = (uint32_t)reg(s, RN(insn));
    unsigned sign = value >> (width - 1) & 1;

    nzcv = sign << 3 | !(value & ((1u << width) - 1)) << 2 | (c << 1) |
           (sign ^ (value >> width & 1));
  }

  set_nzcv(s, nzcv);
}

/* The bits of PSTATE that a CPU without DIT or SSBS does not have. A program
 * reads back what it has written: nothing else depends on them. */
static enum mrun_result pstate_bit(enum a64_kind kind, uint32_t insn,
                                   struct mrun_state *s) {
  /* as in PSTATE and in the register of mrs */
  uint32_t bit = kind == A64_DIT ? 1u << 24 : 1u << 12;

  if (!s->bits)
    return MRUN_UNKNOWN;

  if (insn >> 28 == 0xd && !(insn >> 20 & 1)) { /* msr with an immediate */
    *s->bits = (*s->bits & ~bit) | (insn >> 8 & 1 ? bit : 0);
  } else if (insn >> 21 & 1) { /* mrs */
    if (RD(insn) != 31)
      s->x[RD(insn)] = *s->bits & bit;
  } else {
    *s->bits = (*s->bits & ~bit) | ((uint32_t)reg(s, RD(insn)) & bit);
  }

  return MRUN_DONE;
}

/* braa, blraa, retaa and their forms: the branch without the check of a
 * signature, which no instruction has put there. */
static enum mrun_result branch(uint32_t insn, struct mrun_state *s) {
  unsigned opc = insn >> 21 & 7;
  uint64_t target;

  if (!s->pc)
    return MRUN_UNKNOWN;
  target = reg(s, opc == 2 ? 30 : RN(insn)); /* ret: always x30 */
  if (opc == 1)                              /* blr */
    s->x[30] = *s->pc + 4;
  *s->pc = target;
  return MRUN_JUMP;
}

/* ldraa and ldrab: a load of a doubleword with a signed offset of 10 bits,
 * times 8, with or without writeback. */
static enum mrun_result load_authenticated(uint32_t insn,
                                           struct mrun_state *s) {
  unsigned rn = RN(insn);
  uint64_t address = s->x[rn], value;
  int64_t offset = (int64_t)((uint64_t)(insn >> 22 & 1) << 63 |
                             (uint64_t)(insn >> 12 & 511) << 54) >>
                   54;

  if (rn == 31 && address % 16)
    return MRUN_SP_ALIGN;
  address += (uint64_t)(offset * 8);
  if (access_read8(address, &value) == ACCESS_FAULT)
    return MRUN_FAULT;

  if (insn >> 11 & 1)
    s->x[rn] = address;
  if (RD(insn) != 31)
    s->x[RD(insn)] = value;
  return MRUN_DONE;
}

enum mrun_result emulate_system(enum a64_kind kind, uint32_t insn,
                                struct mrun_state *s) {
  switch (kind) {
  case A64_FLAGM:
  case A64_FLAGM2:
    flag_manipulation(insn, s);
    return MRUN_DONE;
  case A64_SB:
  /* a CPU without them has nothing to restrict predictions with: a barrier */
  case A64_SPECRES:
    __asm__ volatile("dsb sy\n\tisb" ::: "memory");
    return MRUN_DONE;
  case A64_DIT:
  case A64_SSBS:
    return pstate_bit(kind, insn, s);
  /* dc cvap and cvadp: cvac, which faults on the same addresses */
  case A64_DPB:
  case A64_DPB2:
    return access_clean(reg(s, RD(insn))) == ACCESS_FAULT ? MRUN_FAULT
                                                          : MRUN_DONE;
  case A64_PAUTH_BRANCH:
    return branch(insn, s);
  case A64_PAUTH_LOAD:
    return load_authenticated(insn, s);
  /* sign, authenticate and strip: the pointer stays as it is */
  case A64_PAUTH_DATA:
    return MRUN_DONE;
  case A64_PACGA: /* there is no key: every code is 0 */
    if (RD(insn) != 31)
      s->x[RD(insn)] = 0;
    return MRUN_DONE;
  default:
    return MRUN_UNKNOWN;
  }
}
