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

#ifndef OSXCROSS_MACHO_RUN_NATIVE_RUNNER_ARCH_AARCH64_H
#define OSXCROSS_MACHO_RUN_NATIVE_RUNNER_ARCH_AARCH64_H

/* aarch64: the numbers of the system calls, the registers of the register
 * block, the system call instruction and the context of a signal. Included by
 * helper.h. */

typedef unsigned long reg_t;
#define REGS 34
#define AUDIT_ARCH 0xc00000b7u
#define NR_read 63
#define NR_write 64
#define NR_close 57
#define NR_munmap 215
#define NR_mprotect 226
#define NR_mremap 216
#define NR_shmat 196
#define NR_mmap 222
#define NR_prctl 167
#define NR_sigaction 134
#define NR_sigaltstack 132
#define NR_recvmsg 212
#define NR_seccomp 277
#define NR_exit_group 94
#define NR_setitimer 103
#define NR_sigtimedwait 137
#define NR_getpid 172
#define NR_kill 129
#define NR_gettid 178
#define NR_futex 98
#define NR_sigprocmask 135
#define NR_sigpending 136
#define NR_exit 93
#define NR_sched_yield 124
#define NR_sched_getaffinity 123
#define NR_clock_gettime 113
#define NR_clone 220
#define NR_setpgid 154
#define NR_setsid 157
#define NR_fcntl 25
#define S_NUM 16
#define S_A0 0
#define S_PC 32
#define S_SP 31
#define S_RET 0

static inline long sc(long n, long a, long b, long c, long d, long e, long f) {
  register long x8 __asm__("x8") = n;
  register long x0 __asm__("x0") = a;
  register long x1 __asm__("x1") = b;
  register long x2 __asm__("x2") = c;
  register long x3 __asm__("x3") = d;
  register long x4 __asm__("x4") = e;
  register long x5 __asm__("x5") = f;
  __asm__ volatile("svc #0"
                   : "+r"(x0)
                   : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5)
                   : "memory");

  return x0;
}

/* x0-x30, sp, pc, pstate */
#define UC_REGS(uc) ((reg_t *)((char *)(uc) + 0xb8))
#define CTX_REGS 34
#define CTX_FLAGS 33
#define CTX_KEEP(i) 0
/* fpsr, fpcr and v0-v31 of the fpsimd_context, without its header */
#define CTX_FP 528

/* The register block R from the signal context uc. */
static inline void from_uc(reg_t *R, void *uc) {
  reg_t *r = UC_REGS(uc);

  for (int i = 0; i < REGS; i++)
    R[i] = r[i];
}

/* The register block R into the signal context uc. */
static inline void to_uc(reg_t *R, void *uc) {
  reg_t *r = UC_REGS(uc);

  for (int i = 0; i < CTX_FLAGS; i++)
    r[i] = R[i];
  /* N, Z, C, V */
  r[CTX_FLAGS] = (r[CTX_FLAGS] & ~0xf0000000ul) | (R[CTX_FLAGS] & 0xf0000000ul);
}

/* The record with the FP and SIMD registers in uc_mcontext.__reserved: its
 * body, and the size of that. */
static inline char *fp_area(void *uc, u32 *size) {
  /* uc_mcontext.__reserved: records, each with a header of magic and size */
  char *p = (char *)uc + 0x1d0;

  for (char *e = p + 4096; p + 8 <= e && *(u32 *)p;) {
    if (*(u32 *)p == 0x46508001u) {
      *size = 512 + 8;
      return p + 8;
    }
    p += *(u32 *)(p + 4);
  }

  *size = 0;
  return 0;
}

/* The flags of a thread at its start, from the flags f of the program. */
static inline reg_t start_flags(reg_t f) {
  return f & ~0xf0000000ul; /* N, Z, C, V cleared */
}

#endif // OSXCROSS_MACHO_RUN_NATIVE_RUNNER_ARCH_AARCH64_H
