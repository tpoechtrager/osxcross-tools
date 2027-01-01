/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-or-later                          *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  as published by the Free Software Foundation; either version 2     *
 *  or (at your option) any later version; see macho-run/COPYING.      *
 ***********************************************************************/

#ifndef OSXCROSS_MACHO_RUN_NATIVE_RUNNER_ARCH_X86_64_H
#define OSXCROSS_MACHO_RUN_NATIVE_RUNNER_ARCH_X86_64_H

/* x86_64: the numbers of the system calls, the registers of the register block,
 * the system call instruction and the context of a signal. Included by
 * helper.h. */

typedef unsigned long reg_t;
#define REGS 18
#define AUDIT_ARCH 0xc000003eu
#define NR_read 0
#define NR_write 1
#define NR_close 3
#define NR_munmap 11
#define NR_mprotect 10
#define NR_mremap 25
#define NR_shmat 30
#define NR_mmap 9
#define NR_prctl 157
#define NR_sigaction 13
#define NR_sigaltstack 131
#define NR_recvmsg 47
#define NR_seccomp 317
#define NR_exit_group 231
#define NR_setitimer 38
#define NR_sigtimedwait 128
#define NR_getpid 39
#define NR_kill 62
#define NR_gettid 186
#define NR_futex 202
#define NR_sigprocmask 14
#define NR_sigpending 127
#define NR_exit 60
#define NR_sched_yield 24
#define NR_sched_getaffinity 204
#define NR_clock_gettime 228
#define NR_arch_prctl 158
#define NR_clone 56
#define NR_setpgid 109
#define NR_setsid 112
#define NR_fcntl 72
#define S_NUM 0
#define S_A0 1
#define S_PC 10
#define S_SP 7
#define S_RET 0

static inline long sc(long n, long a, long b, long c, long d, long e, long f) {
  register long r10 __asm__("r10") = d;
  register long r8 __asm__("r8") = e;
  register long r9 __asm__("r9") = f;
  long r;
  __asm__ volatile("syscall"
                   : "=a"(r)
                   : "0"(n), "D"(a), "S"(b), "d"(c), "r"(r10), "r"(r8), "r"(r9)
                   : "rcx", "r11", "memory");

  return r;
}

/* uc_mcontext.gregs up to REG_EFL: 18 words */
#define UC_REGS(uc) ((reg_t *)((char *)(uc) + 40))
#define CTX_REGS 18
#define CTX_FLAGS 17
#define CTX_KEEP(i) 0
/* the xsave area of the signal frame (with AMX about 11 KB) */
#define CTX_FP 16384
#define FP_LEGACY 0 /* bytes in front of the fxsave area */
#define SI_SYSCALL 24

/* gregs of x86_64 (R8 = 0, R9, R10, R11, R12-R15, RDI = 8, RSI, RBP, RBX, RDX,
 * RAX = 13, RCX, RSP, RIP = 16) for the slots */
static const signed char greg_of_slot[REGS] = {
    13, 8, 9, 12, 2, 0, 1, 15, 14, 3, 16, 11, 10, 4, 5, 6, 7, CTX_FLAGS};

#include "arch-x86.h"

#endif // OSXCROSS_MACHO_RUN_NATIVE_RUNNER_ARCH_X86_64_H
