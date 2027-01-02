/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// Entry point of the C library image that stands in for libSystem when the loader runs a dyld-linked
// i386 program. The loader binds the imports of the program to the symbols of this image and
// starts here with ecx = the initial stack (argc, argv, envp, apple strings) and edx = main of the
// program (run_mod_init runs the initializers of this image, then run_mod_init_dyn those of the program).
  .text
  .p2align  4
  .globl    start_dyn
start_dyn:
  movl      %ecx, %ebx
  movl      %edx, %esi
  andl      $-16, %ecx
  movl      %ecx, %esp
  subl      $16, %esp
  movl      %ebx, (%esp)
  call      ___libc_init
  movl      %eax, %edi
  call      _run_mod_init
  // After the initializers of this image: the program starts with the default floating point environment.
  fninit
  movl      $0x1f80, (%esp)
  ldmxcsr   (%esp)
  movl      %ebx, (%esp)
  call      _run_mod_init_dyn
  movl      (%ebx), %eax
  leal      4(%ebx), %ecx
  leal      8(%ebx,%eax,4), %edx
  movl      %eax, 0(%esp)
  movl      %ecx, 4(%esp)
  movl      %edx, 8(%esp)
  movl      %edi, 12(%esp)
  call      *%esi
  movl      %eax, (%esp)
  call      _exit
  ud2
