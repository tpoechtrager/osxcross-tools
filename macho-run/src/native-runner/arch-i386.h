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

#ifndef OSXCROSS_MACHO_RUN_NATIVE_RUNNER_ARCH_I386_H
#define OSXCROSS_MACHO_RUN_NATIVE_RUNNER_ARCH_I386_H

/* i386: the numbers of the system calls, the registers of the register block,
 * the system call instruction and the context of a signal. Included by
 * helper.h. */

typedef unsigned int reg_t;
#define REGS 10
#define AUDIT_ARCH 0x40000003u
#define NR_read 3
#define NR_write 4
#define NR_close 6
#define NR_munmap 91
#define NR_mprotect 125
#define NR_mremap 163
#define NR_shmat 397
#define NR_mmap 192 /* mmap2: offset in pages */
#define NR_prctl 172
#define NR_sigaction 174
#define NR_sigaltstack 186
#define NR_recvmsg 372
#define NR_seccomp 354
#define NR_exit_group 252
#define NR_setitimer 104
#define NR_sigtimedwait 177
#define NR_getpid 20
#define NR_kill 37
#define NR_gettid 224
#define NR_futex 240
#define NR_sigprocmask 175
#define NR_sigpending 176
#define NR_exit 1
#define NR_sched_yield 158
#define NR_sched_getaffinity 242
#define NR_clock_gettime 265
#define NR_clone 120
#define NR_setpgid 57
#define NR_setsid 66
#define NR_fcntl 221 /* fcntl64 */
#define S_NUM 0
#define S_A0 1
#define S_PC 8
#define S_SP 7
#define S_RET 0

/* helper-i386.S */
extern long sc(long n, long a, long b, long c, long d, long e, long f);

/* uc_mcontext.gregs of i386: GS = 0, FS, ES, DS, EDI = 4, ESI, EBP, ESP, EBX,
 * EDX, ECX, EAX = 11, TRAPNO, ERR, EIP = 14, CS, EFL = 16, UESP, SS. A context
 * keeps the segment registers of a new thread (the start state). */
#define UC_REGS(uc) ((reg_t *)((char *)(uc) + 20))
#define CTX_REGS 19
#define CTX_FLAGS 16
#define CTX_KEEP(i) ((i) < 4 || (i) == 15 || (i) == 18)
#define CTX_FP 16384
/* struct _fpstate_32: the fsave header in front of the fxsave area */
#define FP_LEGACY 112
#define SI_SYSCALL 16

static const signed char greg_of_slot[REGS] = {11, 10, 9, 8,  5,
                                               4,  6,  7, 14, CTX_FLAGS};

#include "arch-x86.h"

#endif // OSXCROSS_MACHO_RUN_NATIVE_RUNNER_ARCH_I386_H
