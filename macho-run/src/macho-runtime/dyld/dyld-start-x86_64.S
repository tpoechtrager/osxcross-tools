/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// Entry point of the C library image that stands in for libSystem when the loader runs a dyld-linked
// x86_64 program. The loader binds the imports of the program to the symbols of this image and
// starts here with rdi = the initial stack (argc, argv, envp, apple strings) and rsi = main of the
// program (run_mod_init runs the initializers of this image, then run_mod_init_dyn those of the program).
// With bit 0 of rdi set, rsi is the start code of a program with LC_UNIXTHREAD, which gets the stack of a new process.
  .text
  .p2align  4
  .globl    start_dyn
start_dyn:
  movq      %rdi, %r13
  andl      $1, %r13d
  movq      %rdi, %rbx
  andq      $-2, %rbx
  movq      %rsi, %r12
  andq      $-16, %rdi
  movq      %rdi, %rsp
  movq      %rbx, %rdi
  call      ___libc_init
  movq      %rax, %r14
  call      _run_mod_init
  // After the initializers of this image: the program starts with the default floating point environment.
  fninit
  pushq     $0x1f80
  ldmxcsr   (%rsp)
  addq      $8, %rsp
  call      _run_mod_init_dyn
  testq     %r13, %r13
  jne       1f
  movq      (%rbx), %rdi
  leaq      8(%rbx), %rsi
  leaq      16(%rbx,%rdi,8), %rdx
  movq      %r14, %rcx
  call      *%r12
  movl      %eax, %edi
  call      _exit
  ud2
1:
  movq      %rbx, %rsp
  xorl      %ebx, %ebx
  xorl      %edx, %edx
  xorl      %ebp, %ebp
  jmp       *%r12
