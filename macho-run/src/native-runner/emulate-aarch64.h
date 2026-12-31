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

#ifndef OSXCROSS_MACHO_RUN_NATIVE_RUNNER_EMULATE_AARCH64_H
#define OSXCROSS_MACHO_RUN_NATIVE_RUNNER_EMULATE_AARCH64_H

/* Emulation of the arm64 instructions that code for the Apple M1 can use and an
 * ARMv8.0 CPU lacks, see a64_kind in insn-aarch64.h. It knows the registers and
 * the memory of the program, but no signals and nothing of the loader. */

#include "insn-aarch64.h"
#include <stdint.h>

/* The register fields of an instruction. */
#define RD(insn) ((insn) & 31)
#define RN(insn) ((insn) >> 5 & 31)
#define RA(insn) ((insn) >> 10 & 31)
#define RM(insn) ((insn) >> 16 & 31)

struct mrun_state {
  uint64_t *x; /* x0 ... x30, then sp */
  /* v0 ... v31, 0 if there are none: then the vector instructions are
   * MRUN_UNKNOWN */
  uint64_t (*v)[2];
  /* 0 if v is 0. The exception bits and QC of FPSR are only ever set. */
  uint32_t *fpsr, *fpcr;
  uint64_t *pstate; /* N, Z, C and V in bits 31 to 28 */
  uint64_t *pc;     /* of the instruction; 0: branches are MRUN_UNKNOWN */
  /* DIT (bit 24) and SSBS (bit 12) of a CPU without them; 0: their msr and mrs
   * are MRUN_UNKNOWN */
  uint32_t *bits;
};

enum mrun_result {
  MRUN_UNKNOWN, /* not an instruction that is emulated: nothing has changed */
  MRUN_DONE,    /* executed; the caller advances the pc */
  MRUN_JUMP,    /* executed; *pc is the next instruction */
  MRUN_FAULT,   /* an access has failed: no register has changed */
  /* sp is the base register and not aligned to 16 bytes: nothing has changed */
  MRUN_SP_ALIGN
};

enum mrun_result emulate_insn(uint32_t insn, struct mrun_state *s);

/* The value that an exclusive load which was not aligned has read. SIZE is its
 * size field plus 1, 0 without a load. */
struct mrun_exclusive {
  uint64_t address, value;
  unsigned size;
};

/* INSN has raised SIGBUS because its address is not aligned. The CPUs of Apple
 * do such atomic and ordered accesses if they are inside 16 bytes (FEAT_LSE2).
 * WHERE gets the address of the access: a fault has that of the 16 bytes. */
enum mrun_result emulate_unaligned(uint32_t insn, struct mrun_state *s,
                                   struct mrun_exclusive *x, uint64_t *where);

/* emulate-crypto-aarch64.c: AES, PMULL, SHA1, SHA256, SHA512 and CRC32. */
enum mrun_result emulate_crypto(enum a64_kind kind, uint32_t insn,
                                struct mrun_state *s);

/* emulate-system-aarch64.c: the instructions without arithmetic on vectors,
 * from FlagM to pointer authentication. */
enum mrun_result emulate_system(enum a64_kind kind, uint32_t insn,
                                struct mrun_state *s);

/* emulate-float-aarch64.c: FRINTTS, JSCVT and FCMA in single and double
 * precision. s->v is not 0. */
enum mrun_result emulate_float(enum a64_kind kind, uint32_t insn,
                               struct mrun_state *s);

/* emulate-half-aarch64.c: half precision. s->v is not 0. */
enum mrun_result emulate_half(enum a64_kind kind, uint32_t insn,
                              struct mrun_state *s);

/* float-aarch64.S: fmadd (addend + n * m) and fadd of the CPU with the rounding
 * mode, FZ and DN of FPCR. The exception bits that the operation raises are
 * added to *FPSR. The values are in the low bits. */
uint64_t float_fma32(uint64_t addend, uint64_t n, uint64_t m, uint64_t fpcr,
                     uint32_t *fpsr);
uint64_t float_fma64(uint64_t addend, uint64_t n, uint64_t m, uint64_t fpcr,
                     uint32_t *fpsr);
uint64_t float_add32(uint64_t n, uint64_t m, uint64_t fpcr, uint32_t *fpsr);
uint64_t float_add64(uint64_t n, uint64_t m, uint64_t fpcr, uint32_t *fpsr);

/* access-aarch64.S: all accesses to the memory of the program. */
enum access_result {
  ACCESS_DONE,
  /* compare and swap: the memory did not have the expected value and keeps its
   * own */
  ACCESS_DIFFERENT,
  ACCESS_FAULT
};

/* With acquire semantics. The value is zero-extended. */
enum access_result access_load1(uint64_t address, uint64_t *value);
enum access_result access_load2(uint64_t address, uint64_t *value);
enum access_result access_load4(uint64_t address, uint64_t *value);
enum access_result access_load8(uint64_t address, uint64_t *value);

/* With release semantics. */
enum access_result access_store1(uint64_t address, uint64_t value);
enum access_result access_store2(uint64_t address, uint64_t value);
enum access_result access_store4(uint64_t address, uint64_t value);
enum access_result access_store8(uint64_t address, uint64_t value);

/* A plain load of 8 bytes, which need not be aligned, a plain store of 4, dc
 * cvac and ic ivau of the line of ADDRESS. */
enum access_result access_read8(uint64_t address, uint64_t *value);
enum access_result access_write4(uint64_t address, uint64_t value);
enum access_result access_clean(uint64_t address);
enum access_result access_invalidate(uint64_t address);

/* Compare and swap, a full barrier. Only the bits of *EXPECTED that the access
 * has are compared. *EXPECTED becomes the value that was in memory,
 * zero-extended, unless the access faults. */
enum access_result access_cas1(uint64_t address, uint64_t *expected,
                               uint64_t value);
enum access_result access_cas2(uint64_t address, uint64_t *expected,
                               uint64_t value);
enum access_result access_cas4(uint64_t address, uint64_t *expected,
                               uint64_t value);
enum access_result access_cas8(uint64_t address, uint64_t *expected,
                               uint64_t value);
enum access_result access_cas16(uint64_t address, uint64_t expected[2],
                                uint64_t low, uint64_t high);

/* The atomic operations of LSE by their names there, each a full barrier:
 * access_ldadd1 and so on. OPERAND has 64 bits: a smaller one is extended, with
 * its sign for ldsmax and ldsmin and with zeros for the others. *OLD becomes
 * the value that was in memory, zero-extended. */
typedef enum access_result access_atomic(uint64_t address, uint64_t operand,
                                         uint64_t *old);
#define ACCESS_ATOMIC(operation)                                               \
  extern access_atomic access_##operation##1, access_##operation##2,           \
      access_##operation##4, access_##operation##8
ACCESS_ATOMIC(ldadd);
ACCESS_ATOMIC(ldclr);
ACCESS_ATOMIC(ldeor);
ACCESS_ATOMIC(ldset);
ACCESS_ATOMIC(ldsmax);
ACCESS_ATOMIC(ldsmin);
ACCESS_ATOMIC(ldumax);
ACCESS_ATOMIC(ldumin);
ACCESS_ATOMIC(swp);
#undef ACCESS_ATOMIC

/* The functions above lie between access_begin and access_end. When one of them
 * faults, a signal handler continues it at access_failed, which returns
 * ACCESS_FAULT to its caller. */
extern char access_begin[], access_end[], access_failed[];

#endif // OSXCROSS_MACHO_RUN_NATIVE_RUNNER_EMULATE_AARCH64_H
