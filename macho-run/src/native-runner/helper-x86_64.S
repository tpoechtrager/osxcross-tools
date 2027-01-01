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

# Start code of the x86_64 helper (see helper.c). No libc.
#include "direct-call.h"
  .text
  .p2align  4
  .globl    _start
_start:
  xorl      %ebp, %ebp
  andq      $-16, %rsp
  call      helper_main
  ud2

# rt_sigreturn, the return address of the SIGSYS handler: it must lie inside the
# image (seccomp filter)
  .globl    mrun_restorer
mrun_restorer:
  movl      $15, %eax
  syscall
  ud2

# The functions of mrun_direct (mrun-interface.h), called by the C library of
# the program: system calls that need no SIGSYS, as they are inside the image.
# They run on the stack of the program, write nothing there and change only the
# registers that a call may change. Each one ends with the only ret, which
# leave_direct relies on (mrun_direct_call: with the jump at
# mrun_direct_call_return).
  .globl    mrun_direct_begin, mrun_direct_end, mrun_direct_clock
  .globl    mrun_direct_wake, mrun_direct_yield
  .globl    mrun_direct_barrier
mrun_direct_begin:
  .p2align  4
mrun_direct_clock:
  movl      $228, %eax
  syscall
  ret
  .p2align  4
mrun_direct_wake:
  movl      %esi, %edx
  # FUTEX_WAKE, not private: see mrun_fwait in local_call
  movl      $1, %esi
  movl      $202, %eax
  syscall
  ret
  .p2align  4
mrun_direct_yield:
  movl      $24, %eax
  syscall
  ret
  .p2align  4
mrun_direct_barrier:
  xorl      %esi, %esi
  xorl      %edx, %edx
  movl      $324, %eax
  syscall
  ret

# A call to the loader (direct-call.h). The stub jumps here with the registers
# of the call and, in rcx, the address behind its syscall instruction, where
# that instruction leaves it too: the loader sees what it sees after a SIGSYS.
# The stack is not used. The record of the thread is at %gs:-8, as mrun_set_tp
# has said. If the loader does not look at it, the stub makes its system call.
  .globl    mrun_direct_call, mrun_direct_call_return, mrun_direct_call_moved
  .p2align  4
mrun_direct_call:
  movq      %gs:-8, %r11
  testq     %r11, %r11
  jz        4f
  cmpl      $0, DIRECT_LISTENING-DIRECT_MASK(%r11)
  je        4f
  movl      $DIRECT_WAIT, DIRECT_ANSWER-DIRECT_MASK(%r11)
  movq      %rax, DIRECT_ASK-DIRECT_MASK+0(%r11)
  movq      %rdi, DIRECT_ASK-DIRECT_MASK+8(%r11)
  movq      %rsi, DIRECT_ASK-DIRECT_MASK+16(%r11)
  movq      %rdx, DIRECT_ASK-DIRECT_MASK+24(%r11)
  movq      %r10, DIRECT_ASK-DIRECT_MASK+32(%r11)
  movq      %r8, DIRECT_ASK-DIRECT_MASK+40(%r11)
  movq      %r9, DIRECT_ASK-DIRECT_MASK+48(%r11)
  movq      %rsp, DIRECT_ASK-DIRECT_MASK+56(%r11)
  movq      %rcx, DIRECT_ASK-DIRECT_MASK+64(%r11)
  movq      $0x202, DIRECT_ASK-DIRECT_MASK+72(%r11)
  movq      %rcx, DIRECT_ASK-DIRECT_MASK+80(%r11)
  movq      %rbx, DIRECT_ASK-DIRECT_MASK+88(%r11)
  movq      %rbp, DIRECT_ASK-DIRECT_MASK+96(%r11)
  movq      %r12, DIRECT_ASK-DIRECT_MASK+104(%r11)
  movq      %r13, DIRECT_ASK-DIRECT_MASK+112(%r11)
  movq      %r14, DIRECT_ASK-DIRECT_MASK+120(%r11)
  movq      %r15, DIRECT_ASK-DIRECT_MASK+128(%r11)
  movq      $0x202, DIRECT_ASK-DIRECT_MASK+136(%r11)
  lock btrl $0, DIRECT_LISTENING-DIRECT_MASK(%r11)
  jnc       4f
  movl      $1500, %esi
1:
  movl      DIRECT_ANSWER-DIRECT_MASK(%r11), %eax
  testl     %eax, %eax
  jnz       2f
  pause
  decl      %esi
  jnz       1b
  movl      $DIRECT_SOCKET, %edx
  lock cmpxchgl %edx, DIRECT_ANSWER-DIRECT_MASK(%r11)
  je        3f
2:
  cmpl      $DIRECT_DONE, %eax
  jne       3f
  movq      DIRECT_RESULT-DIRECT_MASK(%r11), %rax
mrun_direct_call_return:
  jmp       *%rcx
# SIGILL: its handler receives the messages of the loader (on_fault).
3:
mrun_direct_call_moved:
  ud2
4:
  leaq      -2(%rcx), %r11    # the syscall instruction of the stub
  jmp       *%r11
mrun_direct_end:

# mrun_jump(regs): rdi, rsi, rsp and rip from the block (slots 1, 2, 7, 10). rcx
# holds rip, as the jump goes through it; the other registers are cleared.
  .globl    mrun_jump
mrun_jump:
  movq      %rdi, %rax
  movq      80(%rax), %rcx
  movq      56(%rax), %rsp
  movq      8(%rax), %rdi
  movq      16(%rax), %rsi
  xorl      %edx, %edx
  xorl      %ebx, %ebx
  xorl      %ebp, %ebp
  xorl      %r8d, %r8d
  xorl      %r9d, %r9d
  xorl      %r10d, %r10d
  xorl      %r11d, %r11d
  xorl      %r12d, %r12d
  xorl      %r13d, %r13d
  xorl      %r14d, %r14d
  xorl      %r15d, %r15d
  xorl      %eax, %eax
  jmpq      *%rcx

# long mrun_clone(flags, stack, ctid, fn, arg): clone(2) with
# CLONE_CHILD_CLEARTID at ctid. The child runs fn(arg) on the new stack and
# never returns; the parent gets the result of the system call.
  .globl    mrun_clone
mrun_clone:
  andq      $-16, %rsi
  subq      $16, %rsi
  movq      %rcx, (%rsi)
  movq      %r8, 8(%rsi)
  movq      %rdx, %r10
  xorl      %edx, %edx
  xorl      %r8d, %r8d
  movl      $56, %eax
  syscall
  testq     %rax, %rax
  jnz       1f
  xorl      %ebp, %ebp
  popq      %rax
  popq      %rdi
  call      *%rax
  ud2
1:
  ret
