/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

@ System call stubs. The loader implements the numbers of Darwin where they
@ exist (exit 1, read 3, write 4, mmap 197), 0x1000 for abort and 0x1001 to 0x1003 for the
@ vm functions of Mach (see macho-runtime/libc/mach/mach.c).
  .syntax   unified
  .arm
@ In the section of the C library: the scheduler must not switch threads inside a stub (see
@ include/mrunlibc.h).
  .section  __TEXT,__mrunlibc,regular,pure_instructions
  .p2align  2
  .macro    SYS name, num
  .globl    \name
\name:
  mov       r12, #\num
  svc       #0x80
  bx        lr
  .endm
  .macro    SYSL name, num
  .globl    \name
\name:
  ldr       r12, =\num
  svc       #0x80
  bx        lr
  .ltorg
  .endm
  SYS       ___armv7run_exit, 1
  SYS       _mrun_read, 3
  SYS       _mrun_write, 4
  SYS       _mrun_readv, 120
  SYS       _mrun_writev, 121
  SYS       ___armv7run_open, 5
  SYSL      _mrun_open, 0x1006
  SYSL      _mrun_spawn, 0x1007
  SYSL      _mrun_wait, 0x1008
  SYSL      _mrun_fork, 0x1009
  SYSL      _mrun_execve, 0x100a
  SYSL      _mrun_dup2, 0x100d
  SYSL      _mrun_entropy, 0x100e
  SYSL      _mrun_pipe, 0x100f
  SYSL      _mrun_tnew, 0x1010
  SYSL      _mrun_fwait_raw, 0x1011
  SYSL      _mrun_fwait_sig_raw, 0x1100
  SYSL      _mrun_fwake_raw, 0x1012
  SYSL      _mrun_tyield, 0x1013
  SYSL      _mrun_thread_ctl, 0x1190
  SYSL      _mrun_texit, 0x1014
  SYSL      _mrun_map_low, 0x1015
  SYSL      _mrun_clock, 0x1016
  SYSL      _mrun_host_info, 0x1017
  SYSL      _mrun_terminal_info, 0x1018
  SYSL      _mrun_extras, 0x1160
  SYSL      _mrun_process, 0x1030
  SYSL      _mrun_net, 0x1019
  SYSL      _mrun_kqueue, 0x1150
  SYSL      _mrun_dyld, 0x1031
  SYSL      _mrun_sysinfo, 0x1090
  SYSL      _mrun_vm_query, 0x10a0
  SYSL      _mrun_mach_session, 0x1180
  SYSL      _mrun_renamex, 0x1200
  SYSL      _mrun_sysvipc, 0x1130
  SYSL      _mrun_munmap, 73
  SYSL      _mrun_madvise, 75
  SYSL      _mrun_mmap, 0x1040
  SYSL      _mrun_mprotect, 74
  SYSL      _mrun_msync, 65
  SYSL      _mrun_mlock, 203
  SYSL      _mrun_mincore, 78
  SYSL      _mrun_munlock, 204
  SYSL      _mrun_minherit, 250
  SYSL      _mrun_icache, 0x1041
  SYSL      _mrun_discard, 0x1110
  SYSL      _mrun_sem_open, 0x1111
  SYSL      _mrun_sem, 0x1112
  SYS       _mrun_close, 6
  SYS       _mrun_unlink, 10
  SYS       _getpid, 20
  SYS       _getppid, 39
  SYS       _mrun_kill, 37
  SYS       _mrun_sigaction, 46
  SYS       _mrun_sigprocmask, 48
  SYS       _mrun_sigpending, 52
  SYS       _mrun_sigaltstack, 53
  SYS       _mrun_setitimer, 83
  SYS       _mrun_getitimer, 86
  SYS       _mrun_sigsuspend, 111
  SYSL      _mrun_sigwait, 0x1120
  SYS       _mrun_sigreturn, 184
  SYSL      _mrun_pthread_kill, 328

@ pid_t vfork(void). The child may run on the stack of the parent, so the return address stays in a register during the
@ call. mrun_vfork_failed is in macho-runtime/libc/process/fork.c.
  .globl    _vfork
_vfork:
  ldr       r12, =0x11f0
  svc       #0x80
  cmp       r0, #0
  bxge      lr
  push      {r7, lr}
  bl        _mrun_vfork_failed
  pop       {r7, pc}
  .ltorg

@ The loader starts a signal handler here (ARM state): r0 handler, r1 signal, r2 siginfo_t, r3 ucontext_t. When
@ the handler returns, sigreturn restores the registers of the ucontext_t.
  .globl    _mrun_sigtramp
_mrun_sigtramp:
  mov       r4, r3
  mov       r12, r0
  mov       r0, r1
  mov       r1, r2
  mov       r2, r3
  blx       r12
  mov       r0, r4
  mov       r12, #184
  svc       #0x80
  bkpt      #1
@ Normalize Darwin's ARM and watchOS calling conventions for the loader.
  .globl    _mrun_lseek
_mrun_lseek:
#ifdef __ARM_ARCH_7K__
  ldr       r1, [sp]
#else
  mov       r12, r3
  mov       r3, r2
  mov       r2, r1
  mov       r1, r12
#endif
  mov       r12, #199
  svc       #0x80
  bx        lr
  SYS       _mrun_map, 197
  SYSL      _mrun_info, 0x1004
  SYSL      _mrun_file_extra, 0x1005
  SYS       ___armv7run_abort, 0x1000
  SYSL      ___armv7run_vm_allocate, 0x1001
  SYSL      ___armv7run_vm_deallocate, 0x1002
  SYSL      ___armv7run_vm_remap, 0x1003

@ long mrun_syscall6(const sysarg_t args[6], int number): syscall(). The fifth and sixth argument are on the stack.
  .globl    _mrun_syscall6
_mrun_syscall6:
  mov       r12, r1
  ldr       r1, [r0, #16]
  ldr       r2, [r0, #20]
  push      {r1, r2}
  ldm       r0, {r0-r3}
  svc       #0x80
  add       sp, sp, #8
  bx        lr

@ int setjmp(jmp_buf): r4-r11, sp, lr, d8-d15. Offsets in words: regs 0-9, d8-d15 at 10, then at 104 bytes whether
@ the signal mask was saved and at 108 the mask. setjmp and sigsetjmp(env, 1) save it, _setjmp does not.
  .globl    _setjmp, __setjmp, _sigsetjmp
_setjmp:
  mov       r1, #1
_sigsetjmp:
  str       r1, [r0, #104]
  cmp       r1, #0
  beq       1f
  mov       r3, r0
  add       r2, r0, #108
  mov       r0, #1
  mov       r1, #0
  mov       r12, #48
  svc       #0x80
  mov       r0, r3
  b         1f
__setjmp:
  mov       r1, #0
  str       r1, [r0, #104]
1:
  stmia     r0!, {r4-r11}
  str       sp, [r0], #4
  str       lr, [r0], #4
  vstmia    r0, {d8-d15}
  mov       r0, #0
  bx        lr

  .globl    _longjmp, __longjmp, _siglongjmp
_longjmp:
_siglongjmp:
  ldr       r2, [r0, #104]
  cmp       r2, #0
  beq       __longjmp
  mov       lr, r1
  mov       r3, r0
  mov       r0, #3
  add       r1, r3, #108
  mov       r2, #0
  mov       r12, #48
  svc       #0x80
  mov       r0, r3
  mov       r1, lr
__longjmp:
  ldmia     r0!, {r4-r11}
  ldr       sp, [r0], #4
  ldr       lr, [r0], #4
  vldmia    r0, {d8-d15}
  movs      r0, r1
  moveq     r0, #1
  bx        lr
