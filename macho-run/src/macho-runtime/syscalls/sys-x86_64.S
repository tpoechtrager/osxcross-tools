/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// System call stubs for x86_64. The number goes into eax, the arguments are in rdi, rsi, rdx, r10, r8, r9
// (the fourth one moves from rcx to r10, as on Darwin), `syscall` traps to the loader (the numbers are those
// of macho-runtime/syscalls/sys.S), the result is in rax. A negative result is an error, as for the other architectures: no carry flag.
// The loader implements exit 1, read 3, write 4, mmap 197, 0x1000 for abort and 0x1001 to 0x1003 for the vm
// functions of Mach (see macho-runtime/libc/mach/mach.c).
// In the section of the C library: the scheduler must not switch threads inside a stub (see include/mrunlibc.h).
  .section  __TEXT,__mrunlibc,regular,pure_instructions
  .p2align  4
  .macro    SYS name, num
  .globl    \name
\name:
  movl      $\num, %eax
  movq      %rcx, %r10
  syscall
  ret
  .endm
// The same, but through a function of the native helper where there is one (mrun_direct_call): it needs no SIGSYS. It gets
// the address behind the syscall instruction in rcx, and returns there or, when the loader is not ready, two bytes
// before. The loader recognizes the three instructions from movl to syscall (Signals::afterStubCall).
  .macro    SYSD name, num
  .globl    \name
\name:
  movq      _mrun_direct_call(%rip), %r11
  testq     %r11, %r11
  jnz       1f
  movl      $\num, %eax
  movq      %rcx, %r10
  syscall
2:
  ret
1:
  movl      $\num, %eax
  movq      %rcx, %r10
  leaq      2b(%rip), %rcx
  jmpq      *%r11
  .endm
  .macro    SYSW name, num
  SYS       \name, \num
  .endm
  SYS       ___armv7run_exit, 1
  SYSD      _mrun_read, 3
  SYS       _mrun_write, 4
  SYS       _mrun_readv, 120
  SYS       _mrun_writev, 121
  SYS       _mrun_map, 197
  SYSD      _mrun_info, 0x1004
  SYSD      _mrun_file_extra, 0x1005
  SYS       ___armv7run_abort, 0x1000
  SYS       ___armv7run_vm_allocate, 0x1001
  SYS       ___armv7run_vm_deallocate, 0x1002
  SYS       ___armv7run_vm_remap, 0x1003
  SYS       ___armv7run_open, 5
  SYSD      _mrun_close, 6
  SYS       _mrun_unlink, 10
  SYS       _mrun_getpid, 20
  SYS       _getppid, 39
  SYSD      _mrun_lseek, 199

  SYSD      _mrun_open, 0x1006
  SYS       _mrun_spawn, 0x1007
  SYS       _mrun_wait, 0x1008
  SYS       _mrun_fork, 0x1009
  SYS       _mrun_execve, 0x100a
  SYS       _mrun_dup2, 0x100d
  SYS       _mrun_entropy, 0x100e
  SYS       _mrun_pipe, 0x100f
  SYS       _mrun_tnew, 0x1010
  SYS       _mrun_fwait_raw, 0x1011
  SYS       _mrun_fwait_sig_raw, 0x1100
  SYS       _mrun_fwake_raw, 0x1012
  SYS       _mrun_tyield_raw, 0x1013
  SYS       _mrun_thread_ctl, 0x1190
  SYS       _mrun_texit, 0x1014
  SYS       _mrun_map_low, 0x1015
  SYS       _mrun_clock, 0x1016
  SYS       _mrun_host_info, 0x1017
  SYS       _mrun_direct, 0x1020
  SYS       _mrun_terminal_info, 0x1018
  SYS       _mrun_extras, 0x1160
  SYS       _mrun_process, 0x1030
  SYS       _mrun_net, 0x1019
  SYS       _mrun_kqueue, 0x1150
  SYS       _mrun_dyld, 0x1031
  SYS       _mrun_sysinfo, 0x1090
  SYS       _mrun_vm_query, 0x10a0
  SYS       _mrun_set_tp, 0x1070
  SYS       _mrun_mach_session, 0x1180
  SYS       _mrun_renamex, 0x1200
  SYS       _mrun_sysvipc, 0x1130
  SYS       _mrun_munmap, 73
  SYS       _mrun_madvise, 75
  SYS       _mrun_kill, 37
  SYS       _mrun_sigaction, 46
  SYS       _mrun_sigprocmask, 48
  SYS       _mrun_sigpending, 52
  SYS       _mrun_sigaltstack, 53
  SYS       _mrun_setitimer, 83
  SYS       _mrun_getitimer, 86
  SYS       _mrun_sigsuspend, 111
  SYS       _mrun_sigwait, 0x1120
  SYS       _mrun_sigreturn, 184
  SYS       _mrun_pthread_kill, 328
  SYS       _mrun_mmap, 0x1040
  SYS       _mrun_mprotect, 74
  SYS       _mrun_msync, 65
  SYS       _mrun_mlock, 203
  SYS       _mrun_mincore, 78
  SYS       _mrun_munlock, 204
  SYS       _mrun_minherit, 250
  SYS       _mrun_icache, 0x1041
  SYS       _mrun_discard, 0x1110
  SYS       _mrun_sem_open, 0x1111
  SYS       _mrun_sem, 0x1112

// pid_t vfork(void). The child may run on the stack of the parent, so the return address stays in a register during the
// call. mrun_vfork_failed is in macho-runtime/libc/process/fork.c.
  .globl    _vfork
_vfork:
  popq      %rdi
  movl      $0x11f0, %eax
  movq      %rcx, %r10
  syscall
  pushq     %rdi
  testl     %eax, %eax
  js        1f
  ret
1:
  movl      %eax, %edi
  jmp       _mrun_vfork_failed

// The loader starts a signal handler here, with rsp 16 byte aligned: rdi handler, rsi signal, rdx siginfo_t,
// r10 ucontext_t. When the handler returns, sigreturn restores the registers of the ucontext_t.
  .globl    _mrun_sigtramp
_mrun_sigtramp:
  movq      %rdi, %rax
  movq      %r10, %rbx
  movl      %esi, %edi
  movq      %rdx, %rsi
  movq      %r10, %rdx
  callq     *%rax
  movq      %rbx, %rdi
  movl      $184, %eax
  syscall
  ud2

// long mrun_syscall6(const sysarg_t args[6], int number): syscall().
  .globl    _mrun_syscall6
_mrun_syscall6:
  movl      %esi, %eax
  movq      8(%rdi), %rsi
  movq      16(%rdi), %rdx
  movq      24(%rdi), %r10
  movq      32(%rdi), %r8
  movq      40(%rdi), %r9
  movq      0(%rdi), %rdi
  syscall
  ret

// int setjmp(jmp_buf): rbx, rbp, r12-r15, rsp and the return address (64 bytes of the 148 of jmp_buf), then at 64
// whether the signal mask was saved and at 68 the mask. setjmp and sigsetjmp(env, 1) save it, _setjmp does not.
// With real threads the loader keeps a copy of the mask where the word before %gs:0 points (mrun_mask_shared, struct thr
// in macho-runtime/libc/thread/pthread-stubs.c). setjmp reads it there, and longjmp calls the loader only if the mask
// changes.
  .globl    _setjmp, __setjmp, _sigsetjmp
_setjmp:
  movl      $1, %esi
_sigsetjmp:
  movl      %esi, 64(%rdi)
  testl     %esi, %esi
  jz        1f
  cmpl      $0, _mrun_mask_shared(%rip)
  je        2f
  movq      %gs:-8, %rax
  movl      (%rax), %eax
  movl      %eax, 68(%rdi)
  jmp       1f
2:
  movq      %rdi, %r8
  leaq      68(%rdi), %rdx
  xorl      %esi, %esi
  movl      $1, %edi
  movl      $48, %eax
  syscall
  movq      %r8, %rdi
  jmp       1f
__setjmp:
  movl      $0, 64(%rdi)
1:
  movq      %rbx, 0(%rdi)
  movq      %rbp, 8(%rdi)
  movq      %r12, 16(%rdi)
  movq      %r13, 24(%rdi)
  movq      %r14, 32(%rdi)
  movq      %r15, 40(%rdi)
  leaq      8(%rsp), %rax
  movq      %rax, 48(%rdi)
  movq      (%rsp), %rax
  movq      %rax, 56(%rdi)
  xorl      %eax, %eax
  ret

  .globl    _longjmp, __longjmp, _siglongjmp
_longjmp:
_siglongjmp:
  cmpl      $0, 64(%rdi)
  je        __longjmp
  cmpl      $0, _mrun_mask_shared(%rip)
  je        1f
  movq      %gs:-8, %rax
  movl      (%rax), %eax
  cmpl      68(%rdi), %eax
  je        __longjmp
1:
  movq      %rdi, %r8
  movl      %esi, %r9d
  leaq      68(%rdi), %rsi
  xorl      %edx, %edx
  movl      $3, %edi
  movl      $48, %eax
  syscall
  movq      %r8, %rdi
  movl      %r9d, %esi
__longjmp:
  movl      %esi, %eax
  testl     %eax, %eax
  jnz       1f
  movl      $1, %eax
1:	movq	0(%rdi), %rbx
  movq      8(%rdi), %rbp
  movq      16(%rdi), %r12
  movq      24(%rdi), %r13
  movq      32(%rdi), %r14
  movq      40(%rdi), %r15
  movq      48(%rdi), %rsp
  jmpq      *56(%rdi)
