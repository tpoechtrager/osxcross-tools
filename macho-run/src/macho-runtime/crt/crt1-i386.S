/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// Entry point of static i386 programs. The loader builds the stack like the kernel:
// [esp] = argc, then argv, NULL, envp, NULL, apple strings. The stack is 16 byte aligned at every call.
// crt1-raw.o (-DRAW_EXIT) calls _exit instead of exit() after main.
  .text
  .p2align  4
  .globl    start
start:
  movl      %esp, %ebx
  andl      $-16, %esp
  subl      $16, %esp
  movl      %ebx, (%esp)
  call      ___libc_init
  movl      %eax, %edi
  call      _run_mod_init
  movl      (%ebx), %eax
  leal      4(%ebx), %ecx
  leal      8(%ebx,%eax,4), %edx
  movl      %eax, 0(%esp)
  movl      %ecx, 4(%esp)
  movl      %edx, 8(%esp)
  movl      %edi, 12(%esp)
  call      _main
  movl      %eax, (%esp)
#ifdef RAW_EXIT
  call      __exit
#else
  call      _exit
#endif
  ud2
