/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// The register half of ucontext.c. getcontext and swapcontext save the callee-saved registers, the stack pointer
// and the return address of their caller, then continue in C. mrun_context_load restores them and returns 0 to that
// caller, or starts mrun_context_start with the function and the arguments that makecontext has put there.
#include "ucontext-offsets.h"

#if defined(__x86_64__)
  .macro    SAVE
  leaq      CONTEXT_OFFSET(%rdi), %rax
  movq      %rbx, 0(%rax)
  movq      %rbp, 8(%rax)
  movq      %r12, 16(%rax)
  movq      %r13, 24(%rax)
  movq      %r14, 32(%rax)
  movq      %r15, 40(%rax)
  leaq      8(%rsp), %rdx
  movq      %rdx, 48(%rax)
  movq      (%rsp), %rdx
  movq      %rdx, 56(%rax)
  stmxcsr   112(%rax)
  fnstcw    116(%rax)
  .endm

  .text
  .p2align  4
  .globl    _getcontext
_getcontext:
  SAVE
  jmp       _mrun_getcontext_finish

  .p2align  4
  .globl    _swapcontext
_swapcontext:
  SAVE
  jmp       _mrun_swapcontext_finish

  .p2align  4
  .globl    _mrun_context_load
_mrun_context_load:
  movq      %rdi, %rax
  movq      0(%rax), %rbx
  movq      8(%rax), %rbp
  movq      16(%rax), %r12
  movq      24(%rax), %r13
  movq      32(%rax), %r14
  movq      40(%rax), %r15
  movq      48(%rax), %rsp
  ldmxcsr   112(%rax)
  fldcw     116(%rax)
  movq      64(%rax), %rdi
  movq      72(%rax), %rsi
  movq      80(%rax), %rdx
  movq      88(%rax), %rcx
  movq      96(%rax), %r8
  movq      104(%rax), %r9
  movq      56(%rax), %r11
  xorl      %eax, %eax
  jmpq      *%r11

  .p2align  4
  .globl    _mrun_context_start
_mrun_context_start:
  .cfi_startproc
  .cfi_undefined rip
  callq     *%rbx
  movq      %r12, %rdi
  callq     _mrun_context_end
  ud2
  .cfi_endproc

#elif defined(__arm64__)
  .macro    SAVE
#ifndef __LP64__
  mov       w0, w0
  mov       w1, w1
#endif
  add       x2, x0, #CONTEXT_OFFSET
  stp       x19, x20, [x2, #0]
  stp       x21, x22, [x2, #16]
  stp       x23, x24, [x2, #32]
  stp       x25, x26, [x2, #48]
  stp       x27, x28, [x2, #64]
#ifdef __arm64e__
  mov       x3, sp
  mov       x4, x30
  pacib     x4, x3
  stp       x29, x4, [x2, #80]
#else
  stp       x29, x30, [x2, #80]
  mov       x3, sp
#endif
  str       x3, [x2, #96]
  stp       d8, d9, [x2, #104]
  stp       d10, d11, [x2, #120]
  stp       d12, d13, [x2, #136]
  stp       d14, d15, [x2, #152]
  str       xzr, [x2, #CONTEXT_ARGS]
  .endm

  .text
  .p2align  2
  .globl    _getcontext
_getcontext:
  SAVE
  b         _mrun_getcontext_finish

  .p2align  2
  .globl    _swapcontext
_swapcontext:
  SAVE
  b         _mrun_swapcontext_finish

  .p2align  2
  .globl    _mrun_context_load
_mrun_context_load:
#ifndef __LP64__
  mov       w0, w0
#endif
  mov       x9, x0
  ldp       x19, x20, [x9, #0]
  ldp       x21, x22, [x9, #16]
  ldp       x23, x24, [x9, #32]
  ldp       x25, x26, [x9, #48]
  ldp       x27, x28, [x9, #64]
  ldp       x29, x30, [x9, #80]
  ldr       x10, [x9, #96]
  mov       sp, x10
#ifdef __arm64e__
  autib     x30, x10
#endif
  ldp       d8, d9, [x9, #104]
  ldp       d10, d11, [x9, #120]
  ldp       d12, d13, [x9, #136]
  ldp       d14, d15, [x9, #152]
  ldp       x0, x1, [x9, #168]
  ldp       x2, x3, [x9, #184]
  ldp       x4, x5, [x9, #200]
  ldp       x6, x7, [x9, #216]
  ret

  // x30, the saved pc, is the address of this function when it starts, so ret above ends here.
  .p2align  2
  .globl    _mrun_context_start
_mrun_context_start:
  .cfi_startproc
  .cfi_undefined lr
#ifdef __arm64e__
  blraaz    x19
#else
  blr       x19
#endif
  mov       x0, x20
  bl        _mrun_context_end
  brk       #0
  .cfi_endproc

#elif defined(__arm__)
  .code     32
  .macro    SAVE
  add       r2, r0, #CONTEXT_OFFSET
  stmia     r2!, {r4-r11}
  str       sp, [r2], #4
  str       lr, [r2], #4
  vstmia    r2!, {d8-d15}
  mov       r3, #0
  str       r3, [r2]
  .endm

  .text
  .p2align  2
  .globl    _getcontext
_getcontext:
  SAVE
  b         _mrun_getcontext_finish

  .p2align  2
  .globl    _swapcontext
_swapcontext:
  SAVE
  b         _mrun_swapcontext_finish

  .p2align  2
  .globl    _mrun_context_load
_mrun_context_load:
  mov       r12, r0
  ldmia     r12!, {r4-r11}
  ldr       sp, [r12], #4
  ldr       lr, [r12], #4
  vldmia    r12!, {d8-d15}
  ldmia     r12, {r0-r3}
  bx        lr

  .p2align  2
  .globl    _mrun_context_start
_mrun_context_start:
  blx       r4
  mov       r0, r5
  bl        _mrun_context_end
  udf       #0

#elif defined(__i386__)
  .macro    SAVE
  movl      4(%esp), %eax
  leal      CONTEXT_OFFSET(%eax), %eax
  movl      %ebx, 0(%eax)
  movl      %esi, 4(%eax)
  movl      %edi, 8(%eax)
  movl      %ebp, 12(%eax)
  leal      4(%esp), %edx
  movl      %edx, 16(%eax)
  movl      (%esp), %edx
  movl      %edx, 20(%eax)
  stmxcsr   24(%eax)
  fnstcw    28(%eax)
  .endm

  .text
  .p2align  4
  .globl    _getcontext
_getcontext:
  SAVE
  jmp       _mrun_getcontext_finish

  .p2align  4
  .globl    _swapcontext
_swapcontext:
  SAVE
  jmp       _mrun_swapcontext_finish

  .p2align  4
  .globl    _mrun_context_load
_mrun_context_load:
  movl      4(%esp), %eax
  movl      0(%eax), %ebx
  movl      4(%eax), %esi
  movl      8(%eax), %edi
  movl      12(%eax), %ebp
  movl      16(%eax), %esp
  ldmxcsr   24(%eax)
  fldcw     28(%eax)
  movl      20(%eax), %ecx
  xorl      %eax, %eax
  jmpl      *%ecx

  .p2align  4
  .globl    _mrun_context_start
_mrun_context_start:
  calll     *%ebx
  subl      $12, %esp
  pushl     %esi
  calll     _mrun_context_end
  ud2
#endif
