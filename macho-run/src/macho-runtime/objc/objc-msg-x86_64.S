/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// objc_msgSend and its variants for x86_64. Each one saves the argument registers, asks _mrun_objc_lookup
// (objc-runtime.c) for the method, restores the registers and jumps to it. _mrun_objc_lookup gets the address of
// the saved receiver, which a forwarding target replaces.
//
// Frame below %rbp: xmm0-7 at 0..112, rdi rsi rdx rcx r8 r9 rax at 128..176 (from %rsp).

.macro SAVE
  pushq %rbp
  movq %rsp, %rbp
  leaq -192(%rsp), %rsp // no $ immediates: in a macro of the Darwin assembler $N is an argument
  movdqa %xmm0, 0(%rsp)
  movdqa %xmm1, 16(%rsp)
  movdqa %xmm2, 32(%rsp)
  movdqa %xmm3, 48(%rsp)
  movdqa %xmm4, 64(%rsp)
  movdqa %xmm5, 80(%rsp)
  movdqa %xmm6, 96(%rsp)
  movdqa %xmm7, 112(%rsp)
  movq %rdi, 128(%rsp)
  movq %rsi, 136(%rsp)
  movq %rdx, 144(%rsp)
  movq %rcx, 152(%rsp)
  movq %r8, 160(%rsp)
  movq %r9, 168(%rsp)
  movq %rax, 176(%rsp)
.endm

// Restores the registers and jumps to the IMP in %rax.
.macro RESTORE_JUMP
  movq %rax, %r11
  movdqa 0(%rsp), %xmm0
  movdqa 16(%rsp), %xmm1
  movdqa 32(%rsp), %xmm2
  movdqa 48(%rsp), %xmm3
  movdqa 64(%rsp), %xmm4
  movdqa 80(%rsp), %xmm5
  movdqa 96(%rsp), %xmm6
  movdqa 112(%rsp), %xmm7
  movq 128(%rsp), %rdi
  movq 136(%rsp), %rsi
  movq 144(%rsp), %rdx
  movq 152(%rsp), %rcx
  movq 160(%rsp), %r8
  movq 168(%rsp), %r9
  movq 176(%rsp), %rax
  leave
  jmpq *%r11
.endm

  .text

  .globl _objc_msgSend
  .p2align 4
_objc_msgSend:
  testq %rdi, %rdi
  je Lnil
  SAVE
  leaq 128(%rsp), %rdi
  xorl %edx, %edx
  callq __mrun_objc_lookup
  RESTORE_JUMP
Lnil:
  xorl %eax, %eax
  xorl %edx, %edx
  xorps %xmm0, %xmm0
  xorps %xmm1, %xmm1
  retq

// long double results come in st(0), or st(0) and st(1) for a long double _Complex.
  .globl _objc_msgSend_fpret
  .p2align 4
_objc_msgSend_fpret:
  testq %rdi, %rdi
  jne _objc_msgSend
  fldz
  retq

  .globl _objc_msgSend_fp2ret
  .p2align 4
_objc_msgSend_fp2ret:
  testq %rdi, %rdi
  jne _objc_msgSend
  fldz
  fldz
  retq

// A struct result returned in memory: %rdi is the result, %rsi the receiver, %rdx the selector.
  .globl _objc_msgSend_stret
  .p2align 4
_objc_msgSend_stret:
  testq %rsi, %rsi
  je Lnil_stret
  SAVE
  movq %rdx, %rsi
  leaq 136(%rsp), %rdi
  xorl %edx, %edx
  callq __mrun_objc_lookup_stret
  RESTORE_JUMP
Lnil_stret:
  movq %rdi, %rax
  retq

// %rdi points to struct objc_super { id receiver; Class class; }. objc_msgSendSuper starts the search in
// class, objc_msgSendSuper2 (what Clang calls) in the superclass of class.
  .globl _objc_msgSendSuper
  .p2align 4
_objc_msgSendSuper:
  movq 8(%rdi), %r10
  movq (%rdi), %rdi
  jmp Lsuper

  .globl _objc_msgSendSuper2
  .p2align 4
_objc_msgSendSuper2:
  movq 8(%rdi), %r10
  movq 8(%r10), %r10
  movq (%rdi), %rdi
Lsuper:
  SAVE
  leaq 128(%rsp), %rdi
  movq %r10, %rdx
  callq __mrun_objc_lookup
  RESTORE_JUMP

  .globl _objc_msgSendSuper_stret
  .p2align 4
_objc_msgSendSuper_stret:
  movq 8(%rsi), %r10
  movq (%rsi), %rsi
  jmp Lsuper_stret

  .globl _objc_msgSendSuper2_stret
  .p2align 4
_objc_msgSendSuper2_stret:
  movq 8(%rsi), %r10
  movq 8(%r10), %r10
  movq (%rsi), %rsi
Lsuper_stret:
  SAVE
  leaq 136(%rsp), %rdi
  movq 144(%rsp), %rsi
  movq %r10, %rdx
  callq __mrun_objc_lookup_stret
  RESTORE_JUMP

// An unrecognized message with a result in memory: the receiver and the selector move to the first two arguments.
  .globl __mrun_objc_unrecognized_stret
  .private_extern __mrun_objc_unrecognized_stret
  .p2align 4
__mrun_objc_unrecognized_stret:
  movq %rsi, %rdi
  movq %rdx, %rsi
  jmp __mrun_objc_unrecognized

// method_invoke(receiver, method, args...) calls the method's IMP with its selector in place of the method.
  .globl _method_invoke
  .p2align 4
_method_invoke:
  movq 16(%rsi), %r11
  movq (%rsi), %rsi
  jmpq *%r11

// With a struct result in memory: %rdi the result, %rsi the receiver, %rdx the method.
  .globl _method_invoke_stret
  .p2align 4
_method_invoke_stret:
  movq 16(%rdx), %r11
  movq (%rdx), %rdx
  jmpq *%r11

// IMPs of the runtime's interface that forward a message: objc_msgSend with the same arguments.
  .globl __objc_msgForward
  .p2align 4
__objc_msgForward:
  jmp _objc_msgSend

  .globl __objc_msgForward_stret
  .p2align 4
__objc_msgForward_stret:
  jmp _objc_msgSend_stret

// imp_implementationWithBlock (objc-runtime.c): trampoline i is called as a method (self, _cmd, args...) and calls
// the block in _mrun_objc_block_table[i] as block(self, args...): _cmd is replaced by self, self by the block.
// Each trampoline is 16 bytes long.
  .globl __mrun_objc_block_trampolines
  .p2align 4
__mrun_objc_block_trampolines:
  .set ti, 0
  .rept 512
  movq %rdi, %rsi
  movq __mrun_objc_block_table+8*ti(%rip), %rdi
  jmpq *16(%rdi)
  .p2align 4
  .set ti, ti+1
  .endr
