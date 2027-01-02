/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// Entry point of static x86_64 programs. The loader builds the stack like the kernel:
// [rsp] = argc, then argv, NULL, envp, NULL, apple strings. rsp is 16 byte aligned.
// crt1-raw.o (-DRAW_EXIT) calls _exit instead of exit() after main.
  .text
  .p2align  4
  .globl    start
start:
  // Unicorn starts with the x87 control word and mxcsr 0 (exceptions unmasked, x87 in single precision).
  fninit
  pushq     $0x1f80
  ldmxcsr   (%rsp)
  addq      $8, %rsp
  movq      %rsp, %rbx
  andq      $-16, %rsp
  movq      %rbx, %rdi
  call      ___libc_init
  movq      %rax, %r12
  call      _run_mod_init
  movq      (%rbx), %rdi
  leaq      8(%rbx), %rsi
  leaq      16(%rbx,%rdi,8), %rdx
  movq      %r12, %rcx
  call      _main
  movl      %eax, %edi
#ifdef RAW_EXIT
  call      __exit
#else
  call      _exit
#endif
  ud2
