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

// The floating-point operations of emulate-float-aarch64.c, with the FPCR of
// the program. The helper is built with -mgeneral-regs-only: the kernel
// restores the vector registers, FPSR and FPCR of the program from the signal
// frame.
  .arch     armv8-a+fp
  .text

// Trapped exceptions are not supported: their enable bits (8 to 12 and 15) are
// cleared.
.macro begin name, fpcr
  .globl    \name
  .type     \name, %function
  .p2align  2
\name:
  mrs       x9, fpcr
  bic       x10, \fpcr, #0x1f00
  bic       x10, x10, #0x8000
  msr       fpcr, x10
  msr       fpsr, xzr
.endm

// Restores FPCR and adds the raised exception bits to *fpsr.
.macro end name, fpsr
  mrs       x10, fpsr
  msr       fpcr, x9
  ldr       w11, [\fpsr]
  orr       w11, w11, w10
  str       w11, [\fpsr]
  ret
  .size     \name, . - \name
.endm

// V is s or d, R is w or x.
.macro fma name, v, r
  begin     \name, x3
  fmov      \v\()0, \r\()0
  fmov      \v\()1, \r\()1
  fmov      \v\()2, \r\()2
  fmadd     \v\()0, \v\()1, \v\()2, \v\()0
  fmov      \r\()0, \v\()0
  end       \name, x4
.endm

.macro add_two name, v, r
  begin     \name, x2
  fmov      \v\()0, \r\()0
  fmov      \v\()1, \r\()1
  fadd      \v\()0, \v\()0, \v\()1
  fmov      \r\()0, \v\()0
  end       \name, x3
.endm

  fma       float_fma32, s, w
  fma       float_fma64, d, x
  add_two   float_add32, s, w
  add_two   float_add64, d, x

  .section  .note.GNU-stack, "", %progbits
