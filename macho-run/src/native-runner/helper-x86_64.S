# Start code of the x86_64 helper (see helper.c). No libc.
  .text
  .p2align  4
  .globl    _start
_start:
  xorl      %ebp, %ebp
  andq      $-16, %rsp
  call      helper_main
  ud2

# rt_sigreturn, the return address of the SIGSYS handler: it must lie inside the image (seccomp filter)
  .globl    mrun_restorer
mrun_restorer:
  movl      $15, %eax
  syscall
  ud2

# The functions of mrun_direct (mrun-interface.h), called by the C library of the program: system calls that need no
# SIGSYS, as they are inside the image. They run on the stack of the program, write nothing there and change only the
# registers that a call may change. Each one ends with the only ret, which leave_direct relies on.
  .globl    mrun_direct_begin, mrun_direct_end, mrun_direct_clock, mrun_direct_wake, mrun_direct_yield
mrun_direct_begin:
  .p2align  4
mrun_direct_clock:
  movl      $228, %eax
  syscall
  ret
  .p2align  4
mrun_direct_wake:
  movl      %esi, %edx
  movl      $1, %esi          # FUTEX_WAKE, not private: see mrun_fwait in local_call
  movl      $202, %eax
  syscall
  ret
  .p2align  4
mrun_direct_yield:
  movl      $24, %eax
  syscall
  ret
mrun_direct_end:

# mrun_jump(regs): rdi, rsi, rsp and rip from the block (slots 1, 2, 7, 10), the other registers are cleared.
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

# long mrun_clone(flags, stack, ctid, fn, arg): clone(2) with CLONE_CHILD_CLEARTID at ctid. The child runs fn(arg)
# on the new stack and never returns; the parent gets the result of the system call.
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
