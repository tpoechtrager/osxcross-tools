/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// __tlv_bootstrap is the initial thunk of every thread-local descriptor {thunk, key, offset}. The loader
// does not run dyld, so the thunk stays: it returns the address of the variable in rax. That comes from
// the table of the thread, or from mrun_tls_get in tlv.c, which fills the table. The descriptor is in rdi. Like
// tlv_get_addr it preserves every register except rax (the compiler relies on that).
  .text
  .p2align  4
  .globl    __tlv_bootstrap
__tlv_bootstrap:
  movq      8(%rdi), %rax         // the key: 0 until mrun_tls_get has seen the descriptor
  testq     %rax, %rax
  je        1f
  addq      %gs:-24, %rax         // struct thr, tlv
  movq      (%rax), %rax
  testq     %rax, %rax
  je        1f
  addq      16(%rdi), %rax
  ret
1:
  pushq     %rbp
  movq      %rsp, %rbp
  pushq     %rdi
  pushq     %rsi
  pushq     %rdx
  pushq     %rcx
  pushq     %r8
  pushq     %r9
  pushq     %r10
  pushq     %r11
  subq      $128, %rsp
  movdqa    %xmm0, 0(%rsp)
  movdqa    %xmm1, 16(%rsp)
  movdqa    %xmm2, 32(%rsp)
  movdqa    %xmm3, 48(%rsp)
  movdqa    %xmm4, 64(%rsp)
  movdqa    %xmm5, 80(%rsp)
  movdqa    %xmm6, 96(%rsp)
  movdqa    %xmm7, 112(%rsp)
  call      _mrun_tls_get
  movdqa    0(%rsp), %xmm0
  movdqa    16(%rsp), %xmm1
  movdqa    32(%rsp), %xmm2
  movdqa    48(%rsp), %xmm3
  movdqa    64(%rsp), %xmm4
  movdqa    80(%rsp), %xmm5
  movdqa    96(%rsp), %xmm6
  movdqa    112(%rsp), %xmm7
  addq      $128, %rsp
  popq      %r11
  popq      %r10
  popq      %r9
  popq      %r8
  popq      %rcx
  popq      %rdx
  popq      %rsi
  popq      %rdi
  popq      %rbp
  ret
