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

# Start code of the i386 helper (see helper.c). No libc.
  .text
  .p2align  4
  .globl    _start
_start:
  xorl      %ebp, %ebp
  andl      $-16, %esp
  call      helper_main
  ud2

# rt_sigreturn, the return address of the SIGSYS handler: it must lie inside the
# image (seccomp filter)
  .globl    mrun_restorer
mrun_restorer:
  movl      $173, %eax
  int       $0x80
  ud2

# long sc(n, a, b, c, d, e, f): a system call with up to six arguments (ebx,
# ecx, edx, esi, edi, ebp). Not inline assembly: ebp cannot be an operand there.
  .globl    sc
sc:
  pushl     %ebx
  pushl     %esi
  pushl     %edi
  pushl     %ebp
  movl      20(%esp), %eax
  movl      24(%esp), %ebx
  movl      28(%esp), %ecx
  movl      32(%esp), %edx
  movl      36(%esp), %esi
  movl      40(%esp), %edi
  movl      44(%esp), %ebp
  int       $0x80
  popl      %ebp
  popl      %edi
  popl      %esi
  popl      %ebx
  ret

# mrun_jump(regs): all general registers from the block (eax, ecx, edx, ebx,
# esi, edi, ebp, esp, eip). The eip goes through the word below the new esp,
# which is free.
  .globl    mrun_jump
mrun_jump:
  movl      4(%esp), %eax
  movl      28(%eax), %esp
  pushl     32(%eax)
  movl      4(%eax), %ecx
  movl      8(%eax), %edx
  movl      12(%eax), %ebx
  movl      16(%eax), %esi
  movl      20(%eax), %edi
  movl      24(%eax), %ebp
  movl      (%eax), %eax
  ret

# long mrun_clone(flags, stack, ctid, fn, arg): clone(2) with
# CLONE_CHILD_CLEARTID at ctid. The child runs fn(arg) on the new stack and
# never returns; the parent gets the result of the system call.
  .globl    mrun_clone
mrun_clone:
  pushl     %ebx
  pushl     %esi
  pushl     %edi
  movl      20(%esp), %ecx
  andl      $-16, %ecx
  subl      $20, %ecx
  movl      28(%esp), %eax
  movl      %eax, (%ecx)
  movl      32(%esp), %eax
  movl      %eax, 4(%ecx)
  movl      16(%esp), %ebx
  movl      24(%esp), %edi
  xorl      %edx, %edx
  xorl      %esi, %esi
  movl      $120, %eax
  int       $0x80
  testl     %eax, %eax
  jnz       1f
  xorl      %ebp, %ebp
  popl      %eax
  call      *%eax
  ud2
1:
  popl      %edi
  popl      %esi
  popl      %ebx
  ret
