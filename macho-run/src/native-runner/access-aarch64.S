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

// The accesses to the memory of the program for the emulation, see
// emulate-aarch64.h. The functions keep sp and x30, so access_failed can return
// for each of them.
  .text
  .p2align  2
  .globl    access_begin
access_begin:

.macro load size, insn, value
  .globl    access_load\size
access_load\size:
  \insn     \value, [x0]
  str       x2, [x1]
  mov       w0, #0
  ret
.endm

.macro store size, insn, value
  .globl    access_store\size
access_store\size:
  \insn     \value, [x0]
  mov       w0, #0
  ret
.endm

  .globl    access_read8
access_read8:
  ldr       x2, [x0]
  str       x2, [x1]
  mov       w0, #0
  ret

  .globl    access_write4
access_write4:
  str       w1, [x0]
  mov       w0, #0
  ret

  .globl    access_clean
access_clean:
  dc        cvac, x0
  mov       w0, #0
  ret

  .globl    access_invalidate
access_invalidate:
  ic        ivau, x0
  mov       w0, #0
  ret

// A value that differs is stored again: the instructions need the permission to
// write in this case too, and the pair of ldaxp is one atomic value only if
// stlxp succeeds.
.macro cas size, suffix, r, extend:vararg
  .globl    access_cas\size
access_cas\size:
  ldr       x3, [x1]
  dmb       ish
1:
  ldaxr\suffix \r\()4, [x0]
  cmp       \r\()4, \r\()3 \extend
  csel      x5, x2, x4, eq
  stlxr\suffix w6, \r\()5, [x0]
  cbnz      w6, 1b
  dmb       ish
  str       x4, [x1]
  cset      w0, ne
  ret
.endm

// An atomic operation of LSE. It must compute the new value between ldaxr and
// stlxr: a compare and swap with a value that was computed before fails after
// every change by another thread, and against a loop without a pause it can
// take several times as long. compute_OPERATION gets the old value in x3 and
// the operand in x1 and leaves the new value in x4.
.macro atomic operation, size, suffix, r, extend
  .globl    access_\operation\size
access_\operation\size:
  dmb       ish
1:
  ldaxr\suffix \r\()3, [x0]
  compute_\operation \extend, \r\()3
  stlxr\suffix w5, \r\()4, [x0]
  cbnz      w5, 1b
  dmb       ish
  str       x3, [x2]
  mov       w0, #0
  ret
.endm

.macro compute_ldadd extend, value
  add       x4, x3, x1
.endm

.macro compute_ldclr extend, value
  bic       x4, x3, x1
.endm

.macro compute_ldeor extend, value
  eor       x4, x3, x1
.endm

.macro compute_ldset extend, value
  orr       x4, x3, x1
.endm

.macro compute_ldsmax extend, value
  \extend   x6, \value
  cmp       x6, x1
  csel      x4, x3, x1, gt
.endm

.macro compute_ldsmin extend, value
  \extend   x6, \value
  cmp       x6, x1
  csel      x4, x3, x1, lt
.endm

.macro compute_ldumax extend, value
  cmp       x3, x1
  csel      x4, x3, x1, hi
.endm

.macro compute_ldumin extend, value
  cmp       x3, x1
  csel      x4, x3, x1, lo
.endm

.macro compute_swp extend, value
  mov       x4, x1
.endm

  load      1, ldarb, w2
  load      2, ldarh, w2
  load      4, ldar, w2
  load      8, ldar, x2

  store     1, stlrb, w1
  store     2, stlrh, w1
  store     4, stlr, w1
  store     8, stlr, x1

  cas       1, b, w, , uxtb
  cas       2, h, w, , uxth
  cas       4, , w
  cas       8, , x

  .globl    access_cas16
access_cas16:
  ldp       x4, x5, [x1]
  dmb       ish
1:
  ldaxp     x6, x7, [x0]
  cmp       x6, x4
  ccmp      x7, x5, #0, eq
  csel      x8, x2, x6, eq
  csel      x9, x3, x7, eq
  stlxp     w10, x8, x9, [x0]
  cbnz      w10, 1b
  dmb       ish
  stp       x6, x7, [x1]
  cset      w0, ne
  ret

  .irp      operation,ldadd,ldclr,ldeor,ldset,ldsmax,ldsmin,ldumax,ldumin,swp
  atomic    \operation, 1, b, w, sxtb
  atomic    \operation, 2, h, w, sxth
  atomic    \operation, 4, , w, sxtw
  atomic    \operation, 8, , x, mov
  .endr

  .globl    access_failed
access_failed:
  mov       w0, #2 // ACCESS_FAULT
  ret

  .globl    access_end
access_end:
