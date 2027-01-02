/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// System call stubs for arm64. The number goes into x16, svc #0x80 traps to the loader (the
// numbers are those of macho-runtime/syscalls/sys.S), the result is in x0. The loader implements exit 1, read 3, write
// 4, mmap 197, 0x1000 for abort and 0x1001 to 0x1003 for the vm functions of Mach (see macho-runtime/libc/mach/mach.c).
// In the section of the C library: the scheduler must not switch threads inside a stub (see include/mrunlibc.h).
  .section  __TEXT,__mrunlibc,regular,pure_instructions
  .p2align  2
  .macro    SYS name, num
  .globl    \name
\name:
  mov       x16, #\num
  svc       #0x80
  ret
  .endm
  .macro    SYSW name, num
  SYS       \name, \num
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
  SYSW      _mrun_lseek, 199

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
  mov       x16, #0x11f0
  svc       #0x80
  tbnz      w0, #31, 1f
  ret
1:
  b         _mrun_vfork_failed

// The loader starts a signal handler here: x0 handler, x1 signal, x2 siginfo_t, x3 ucontext_t. When the handler
// returns, sigreturn restores the registers of the ucontext_t.
  .globl    _mrun_sigtramp
_mrun_sigtramp:
  mov       x9, x0
  mov       x19, x3
  mov       w0, w1
  mov       x1, x2
  mov       x2, x3
#ifdef __arm64e__
  blraaz    x9
#else
  blr       x9
#endif
  mov       x0, x19
  mov       x16, #184
  svc       #0x80
  brk       #1

// long mrun_syscall6(const sysarg_t args[6], int number): syscall().
  .globl    _mrun_syscall6
_mrun_syscall6:
  mov       w16, w1
  ldp       x4, x5, [x0, #32]
  ldp       x2, x3, [x0, #16]
  ldp       x0, x1, [x0]
  svc       #0x80
  ret

// int setjmp(jmp_buf): x19-x28, fp, lr, sp, d8-d15 (168 bytes of the 192 of jmp_buf), then at 176 whether the
// signal mask was saved and at 180 the mask. setjmp and sigsetjmp(env, 1) save it, _setjmp does not. On arm64e, lr is
// signed with the stack pointer.
  .globl    _setjmp, __setjmp, _sigsetjmp
_setjmp:
  mov       w1, #1
_sigsetjmp:
  str       w1, [x0, #176]
  cbz       w1, 1f
  mov       x9, x0
  add       x2, x0, #180
  mov       x0, #1
  mov       x1, #0
  mov       x16, #48
  svc       #0x80
  mov       x0, x9
  b         1f
__setjmp:
  str       wzr, [x0, #176]
1:
  stp       x19, x20, [x0], #16
  stp       x21, x22, [x0], #16
  stp       x23, x24, [x0], #16
  stp       x25, x26, [x0], #16
  stp       x27, x28, [x0], #16
#ifdef __arm64e__
  mov       x3, sp
  mov       x4, x30
  pacib     x4, x3
  stp       x29, x4, [x0], #16
#else
  stp       x29, x30, [x0], #16
  mov       x3, sp
#endif
  str       x3, [x0], #8
  stp       d8, d9, [x0], #16
  stp       d10, d11, [x0], #16
  stp       d12, d13, [x0], #16
  stp       d14, d15, [x0]
  mov       w0, #0
  ret

  .globl    _longjmp, __longjmp, _siglongjmp
_longjmp:
_siglongjmp:
  ldr       w9, [x0, #176]
  cbz       w9, __longjmp
  mov       x10, x0
  mov       x11, x1
  mov       x0, #3
  add       x1, x10, #180
  mov       x2, #0
  mov       x16, #48
  svc       #0x80
  mov       x0, x10
  mov       x1, x11
__longjmp:
  mov       w2, w1
  ldp       x19, x20, [x0], #16
  ldp       x21, x22, [x0], #16
  ldp       x23, x24, [x0], #16
  ldp       x25, x26, [x0], #16
  ldp       x27, x28, [x0], #16
  ldp       x29, x30, [x0], #16
  ldr       x3, [x0], #8
  mov       sp, x3
#ifdef __arm64e__
  autib     x30, x3
#endif
  ldp       d8, d9, [x0], #16
  ldp       d10, d11, [x0], #16
  ldp       d12, d13, [x0], #16
  ldp       d14, d15, [x0]
  cmp       w2, #0
  csinc     w0, w2, wzr, ne
  ret

// ___chkstk_darwin: the prologue of a function with a large frame calls it with the size of the frame in x9. It
// touches the stack down to sp - x9, one page at a time, so that a stack overflow faults at the guard page
// and not somewhere beyond. x9 is kept; x16 and x17 are scratch registers.
  .globl    ___chkstk_darwin
___chkstk_darwin:
  mov       x17, sp
  mov       x16, x9
1:
  cmp       x16, #0x1000
  b.ls      2f
  sub       x17, x17, #0x1000
  ldr       xzr, [x17]
  sub       x16, x16, #0x1000
  b         1b
2:
  sub       x17, x17, x16
  ldr       xzr, [x17]
  ret
