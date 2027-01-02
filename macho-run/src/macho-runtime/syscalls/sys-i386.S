/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// System call stubs for i386. The arguments come on the stack (cdecl); a stub loads the first six into ecx,
// edx, ebx, esi, edi and ebp, the number into eax, and `int $0x80` traps to the loader (the numbers are those
// of macho-runtime/syscalls/sys.S). The result is in eax, the upper half of a 64-bit result (lseek,
// mrun_clock) in edx. A negative result is an error, as for the other architectures: no carry flag.
// The registers that cdecl preserves (ebx, esi, edi, ebp) are saved around the trap.
// In the section of the C library: the scheduler must not switch threads inside a stub (see include/mrunlibc.h).
  .section  __TEXT,__mrunlibc,regular,pure_instructions
  .p2align  4
  .macro    SYS name, num
  .globl    \name
\name:
  pushl     %ebx
  pushl     %esi
  pushl     %edi
  pushl     %ebp
  movl      20(%esp), %ecx
  movl      24(%esp), %edx
  movl      28(%esp), %ebx
  movl      32(%esp), %esi
  movl      36(%esp), %edi
  movl      40(%esp), %ebp
  movl      $\num, %eax
  int       $0x80
  popl      %ebp
  popl      %edi
  popl      %esi
  popl      %ebx
  ret
  .endm
  SYS       ___armv7run_exit, 1
  SYS       _mrun_read, 3
  SYS       _mrun_write, 4
  SYS       _mrun_readv, 120
  SYS       _mrun_writev, 121
  SYS       _mrun_map, 197
  SYS       _mrun_info, 0x1004
  SYS       _mrun_file_extra, 0x1005
  SYS       ___armv7run_abort, 0x1000
  SYS       ___armv7run_vm_allocate, 0x1001
  SYS       ___armv7run_vm_deallocate, 0x1002
  SYS       ___armv7run_vm_remap, 0x1003
  SYS       ___armv7run_open, 5
  SYS       _mrun_close, 6
  SYS       _mrun_unlink, 10
  SYS       _getpid, 20
  SYS       _getppid, 39

  SYS       _mrun_open, 0x1006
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
  SYS       _mrun_tyield, 0x1013
  SYS       _mrun_thread_ctl, 0x1190
  SYS       _mrun_texit, 0x1014
  SYS       _mrun_map_low, 0x1015
  SYS       _mrun_clock, 0x1016
  SYS       _mrun_host_info, 0x1017
  SYS       _mrun_terminal_info, 0x1018
  SYS       _mrun_extras, 0x1160
  SYS       _mrun_process, 0x1030
  SYS       _mrun_net, 0x1019
  SYS       _mrun_kqueue, 0x1150
  SYS       _mrun_dyld, 0x1031
  SYS       _mrun_sysinfo, 0x1090
  SYS       _mrun_vm_query, 0x10a0
  SYS       _mrun_mach_session, 0x1180
  SYS       _mrun_renamex, 0x1200
  SYS       _mrun_sysvipc, 0x1130
  SYS       _mrun_set_tp, 0x1070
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
  popl      %ecx
  movl      $0x11f0, %eax
  int       $0x80
  pushl     %ecx
  testl     %eax, %eax
  js        1f
  ret
1:
  subl      $8, %esp
  pushl     %eax
  calll     _mrun_vfork_failed
  addl      $12, %esp
  ret

// The loader starts a signal handler here, with esp 16 byte aligned: ecx handler, edx signal, ebx siginfo_t, esi
// ucontext_t. The handler gets them on the stack (cdecl). When it returns, sigreturn restores the registers of the
// ucontext_t.
  .globl    _mrun_sigtramp
_mrun_sigtramp:
  subl      $4, %esp
  pushl     %esi
  pushl     %ebx
  pushl     %edx
  calll     *%ecx
  movl      %esi, %ecx
  movl      $184, %eax
  int       $0x80
  ud2

// off_t lseek(int fd, off_t offset, int whence): the loader takes the 32-bit layout of sys.S, fd in the first
// register, whence in the second and the offset in the third and fourth (low half first).
  .globl    _mrun_lseek
_mrun_lseek:
  pushl     %ebx
  pushl     %esi
  movl      12(%esp), %ecx
  movl      24(%esp), %edx
  movl      16(%esp), %ebx
  movl      20(%esp), %esi
  movl      $199, %eax
  int       $0x80
  popl      %esi
  popl      %ebx
  ret

// long mrun_syscall6(const sysarg_t args[6], int number): syscall().
  .globl    _mrun_syscall6
_mrun_syscall6:
  pushl     %ebx
  pushl     %esi
  pushl     %edi
  pushl     %ebp
  movl      20(%esp), %eax
  movl      0(%eax), %ecx
  movl      4(%eax), %edx
  movl      8(%eax), %ebx
  movl      12(%eax), %esi
  movl      16(%eax), %edi
  movl      20(%eax), %ebp
  movl      24(%esp), %eax
  int       $0x80
  popl      %ebp
  popl      %edi
  popl      %esi
  popl      %ebx
  ret

// int setjmp(jmp_buf): ebx, esi, edi, ebp, esp and the return address (24 bytes of the 72 of jmp_buf), then at 24
// whether the signal mask was saved and at 28 the mask. setjmp and sigsetjmp(env, 1) save it, _setjmp does not.
// sigprocmask (48) takes how in ecx, set in edx and the old mask in ebx.
  .globl    _setjmp, __setjmp, _sigsetjmp
_setjmp:
  movl      4(%esp), %eax
  movl      $1, 24(%eax)
  jmp       2f
_sigsetjmp:
  movl      4(%esp), %eax
  movl      8(%esp), %ecx
  movl      %ecx, 24(%eax)
  testl     %ecx, %ecx
  jz        1f
2:
  pushl     %ebx
  leal      28(%eax), %ebx
  xorl      %edx, %edx
  movl      $1, %ecx
  movl      $48, %eax
  int       $0x80
  popl      %ebx
  movl      4(%esp), %eax
  jmp       1f
__setjmp:
  movl      4(%esp), %eax
  movl      $0, 24(%eax)
1:
  movl      %ebx, 0(%eax)
  movl      %esi, 4(%eax)
  movl      %edi, 8(%eax)
  movl      %ebp, 12(%eax)
  leal      4(%esp), %ecx
  movl      %ecx, 16(%eax)
  movl      (%esp), %ecx
  movl      %ecx, 20(%eax)
  xorl      %eax, %eax
  ret

  .globl    _longjmp, __longjmp, _siglongjmp
_longjmp:
_siglongjmp:
  movl      4(%esp), %ecx
  cmpl      $0, 24(%ecx)
  je        __longjmp
  pushl     %ebx
  leal      28(%ecx), %edx
  xorl      %ebx, %ebx
  movl      $3, %ecx
  movl      $48, %eax
  int       $0x80
  popl      %ebx
__longjmp:
  movl      4(%esp), %ecx
  movl      8(%esp), %eax
  testl     %eax, %eax
  jnz       1f
  movl      $1, %eax
1:
  movl      0(%ecx), %ebx
  movl      4(%ecx), %esi
  movl      8(%ecx), %edi
  movl      12(%ecx), %ebp
  movl      16(%ecx), %esp
  jmp       *20(%ecx)
