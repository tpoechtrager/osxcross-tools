/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// __tlv_bootstrap is the initial thunk of every thread-local descriptor {thunk, key, offset}. The loader
// does not run dyld, so the thunk stays: it returns the address of the variable in eax (mrun_tls_get in
// tlv.c); the descriptor is in eax. It preserves every register except eax and ecx, as dyld's
// tlv_get_addr does, and sets ecx to a poison value before it returns: a compiler that keeps a value in
// ecx over the call must fail here, not only on a Mac.
  .text
  .p2align  4
  .globl    __tlv_bootstrap
__tlv_bootstrap:
  pushl     %ebp
  movl      %esp, %ebp
  pushl     %edx
  andl      $-16, %esp
  subl      $144, %esp
  movdqa    %xmm0, 16(%esp)
  movdqa    %xmm1, 32(%esp)
  movdqa    %xmm2, 48(%esp)
  movdqa    %xmm3, 64(%esp)
  movdqa    %xmm4, 80(%esp)
  movdqa    %xmm5, 96(%esp)
  movdqa    %xmm6, 112(%esp)
  movdqa    %xmm7, 128(%esp)
  movl      %eax, (%esp)
  call      _mrun_tls_get
  movdqa    16(%esp), %xmm0
  movdqa    32(%esp), %xmm1
  movdqa    48(%esp), %xmm2
  movdqa    64(%esp), %xmm3
  movdqa    80(%esp), %xmm4
  movdqa    96(%esp), %xmm5
  movdqa    112(%esp), %xmm6
  movdqa    128(%esp), %xmm7
  movl      -4(%ebp), %edx
  movl      %ebp, %esp
  popl      %ebp
  movl      $0xdeadbeef, %ecx
  ret
