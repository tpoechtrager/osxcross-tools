// System call stubs for i386. The arguments come on the stack (cdecl); a stub loads the first six into ecx,
// edx, ebx, esi, edi and ebp, the number into eax, and `int $0x80` traps to the loader (the numbers are those
// of macho-runtime/syscalls/sys.S). The result is in eax, the upper half of a 64-bit result (lseek,
// emu_clock) in edx. A negative result is an error, as for the other architectures: no carry flag.
// The registers that cdecl preserves (ebx, esi, edi, ebp) are saved around the trap.
// In the section of the C library: the scheduler must not switch threads inside a stub (see include/emulibc.h).
  .section  __TEXT,__emulibc,regular,pure_instructions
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
  SYS       _emu_read, 3
  SYS       _emu_write, 4
  SYS       _emu_readv, 120
  SYS       _emu_writev, 121
  SYS       _emu_map, 197
  SYS       _emu_info, 0x1004
  SYS       _emu_file_extra, 0x1005
  SYS       ___armv7run_abort, 0x1000
  SYS       ___armv7run_vm_allocate, 0x1001
  SYS       ___armv7run_vm_deallocate, 0x1002
  SYS       ___armv7run_vm_remap, 0x1003
  SYS       ___armv7run_open, 5
  SYS       _emu_close, 6
  SYS       _emu_unlink, 10
  SYS       _getpid, 20
  SYS       _getppid, 39

  SYS       _emu_open, 0x1006
  SYS       _emu_spawn, 0x1007
  SYS       _emu_wait, 0x1008
  SYS       _emu_fork, 0x1009
  SYS       _emu_execve, 0x100a
  SYS       _emu_dup2, 0x100d
  SYS       _arc4random, 0x100e
  SYS       _emu_pipe, 0x100f
  SYS       _emu_tnew, 0x1010
  SYS       _emu_fwait_raw, 0x1011
  SYS       _emu_fwait_sig_raw, 0x1100
  SYS       _emu_fwake_raw, 0x1012
  SYS       _emu_tyield, 0x1013
  SYS       _emu_thread_ctl, 0x1190
  SYS       _emu_texit, 0x1014
  SYS       _emu_map_low, 0x1015
  SYS       _emu_clock, 0x1016
  SYS       _emu_host_info, 0x1017
  SYS       _emu_terminal_info, 0x1018
  SYS       _emu_extras, 0x1160
  SYS       _emu_process, 0x1030
  SYS       _emu_net, 0x1019
  SYS       _emu_kqueue, 0x1150
  SYS       _emu_dyld, 0x1031
  SYS       _emu_sysinfo, 0x1090
  SYS       _emu_vm_query, 0x10a0
  SYS       _emu_mach_session, 0x1180
  SYS       _emu_renamex, 0x1200
  SYS       _emu_sysvipc, 0x1130
  SYS       _emu_set_tp, 0x1070
  SYS       _emu_munmap, 73
  SYS       _emu_madvise, 75
  SYS       _emu_kill, 37
  SYS       _emu_sigaction, 46
  SYS       _emu_sigprocmask, 48
  SYS       _emu_sigpending, 52
  SYS       _emu_sigaltstack, 53
  SYS       _emu_setitimer, 83
  SYS       _emu_getitimer, 86
  SYS       _emu_sigsuspend, 111
  SYS       _emu_sigwait, 0x1120
  SYS       _emu_sigreturn, 184
  SYS       _emu_pthread_kill, 328
  SYS       _emu_mmap, 0x1040
  SYS       _emu_mprotect, 74
  SYS       _emu_msync, 65
  SYS       _emu_mlock, 203
  SYS       _emu_mincore, 78
  SYS       _emu_munlock, 204
  SYS       _emu_minherit, 250
  SYS       _emu_icache, 0x1041
  SYS       _emu_discard, 0x1110
  SYS       _emu_sem_open, 0x1111
  SYS       _emu_sem, 0x1112

// pid_t vfork(void). The child may run on the stack of the parent, so the return address stays in a register during the
// call. emu_vfork_failed is in macho-runtime/libc/process/fork.c.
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
  calll     _emu_vfork_failed
  addl      $12, %esp
  ret

// The loader starts a signal handler here, with esp 16 byte aligned: ecx handler, edx signal, ebx siginfo_t, esi
// ucontext_t. The handler gets them on the stack (cdecl). When it returns, sigreturn restores the registers of the
// ucontext_t.
  .globl    _emu_sigtramp
_emu_sigtramp:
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
  .globl    _emu_lseek
_emu_lseek:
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

// long emu_syscall6(const sysarg_t args[6], int number): syscall().
  .globl    _emu_syscall6
_emu_syscall6:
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
