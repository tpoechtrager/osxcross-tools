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

#ifndef OSXCROSS_MACHO_RUN_NATIVE_RUNNER_ARCH_X86_H
#define OSXCROSS_MACHO_RUN_NATIVE_RUNNER_ARCH_X86_H

/* What arch-x86_64.h and arch-i386.h share: the context of a signal. */

#define USER_FLAGS 0xcd5 /* CF, PF, AF, ZF, SF, DF, OF */

/* The register block R from the signal context uc. */
static inline void from_uc(reg_t *R, void *uc) {
  const reg_t *g = UC_REGS(uc);

  for (int i = 0; i < REGS; i++)
    R[i] = g[(int)greg_of_slot[i]];
}

/* The register block R into the signal context uc. */
static inline void to_uc(reg_t *R, void *uc) {
  reg_t *g = UC_REGS(uc);
  reg_t flags =
      (g[CTX_FLAGS] & ~(reg_t)USER_FLAGS) | (R[REGS - 1] & USER_FLAGS);

  for (int i = 0; i < REGS; i++)
    g[(int)greg_of_slot[i]] = R[i];
  g[CTX_FLAGS] = flags;
}

/* The xsave area that uc_mcontext.fpregs points to (after the 23 gregs of
 * x86_64, the 19 of i386); its software bytes (at offset 464 of the fxsave
 * area) give the size. */
static inline char *fp_area(void *uc, u32 *size) {
  char *p =
      *(char **)((char *)UC_REGS(uc) + (sizeof(reg_t) == 8 ? 23 * 8 : 19 * 4));

  if (!p) {
    *size = 0;
    return 0;
  }

  char *fx = p + FP_LEGACY;

  *size = FP_LEGACY +
          (*(u32 *)(fx + 464) == 0x46505853u ? *(u32 *)(fx + 480) : 512);
  return p;
}

/* The flags of a thread at its start, from the flags f of the program. */
static inline reg_t start_flags(reg_t f) {
  (void)f;
  return 0x202; /* IF */
}

#endif // OSXCROSS_MACHO_RUN_NATIVE_RUNNER_ARCH_X86_H
