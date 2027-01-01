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

#ifndef OSXCROSS_MACHO_RUN_NATIVE_RUNNER_ARCH_ARM_H
#define OSXCROSS_MACHO_RUN_NATIVE_RUNNER_ARCH_ARM_H

/* 32-bit ARM: the numbers of the system calls, the registers of the register
 * block, the system call instruction and the context of a signal. Included by
 * helper.h. */

typedef unsigned int reg_t;
#define REGS 18 /* even: 64-bit words follow the block */
#define AUDIT_ARCH 0x40000028u
#define NR_read 3
#define NR_write 4
#define NR_close 6
#define NR_munmap 91
#define NR_mprotect 125
#define NR_mremap 163
#define NR_shmat 305
#define NR_mmap 192 /* mmap2: offset in pages */
#define NR_prctl 172
#define NR_sigaction 174
#define NR_sigaltstack 186
#define NR_recvmsg 297
#define NR_seccomp 383
#define NR_exit_group 248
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
#define NR_clock_gettime 263
#define NR_clone 120
#define NR_setpgid 57
#define NR_setsid 66
#define NR_fcntl 221 /* fcntl64 */
#define NR_cacheflush 0xf0002
#define S_NUM 12
#define S_A0 0
#define S_PC 15
#define S_SP 13
#define S_RET 0

static inline long sc(long n, long a, long b, long c, long d, long e, long f) {
  register long r7 __asm__("r7") = n;
  register long r0 __asm__("r0") = a;
  register long r1 __asm__("r1") = b;
  register long r2 __asm__("r2") = c;
  register long r3 __asm__("r3") = d;
  register long r4 __asm__("r4") = e;
  register long r5 __asm__("r5") = f;
  __asm__ volatile("svc #0"
                   : "+r"(r0)
                   : "r"(r7), "r"(r1), "r"(r2), "r"(r3), "r"(r4), "r"(r5)
                   : "memory");

  return r0;
}

/* uc_mcontext.arm_r0 ... arm_pc, arm_cpsr: 17 words */
#define UC_REGS(uc) ((reg_t *)((char *)(uc) + 32))
#define CTX_REGS 17
#define CTX_FLAGS 16
#define CTX_KEEP(i) 0
#define CTX_FP 304 /* the VFP record of uc_regspace, without its header */
#define TFLAG 0x20u
#define USER_FLAGS 0xfe0ffc00u /* N, Z, C, V, Q, IT, GE */

/* The register block R from the signal context uc. */
static inline void from_uc(reg_t *R, void *uc) {
  reg_t *r = UC_REGS(uc);

  for (int i = 0; i < CTX_REGS; i++)
    R[i] = r[i];
  /* the Thumb bit travels in bit 0 of the pc, as in Unicorn */
  R[15] |= (r[16] >> 5) & 1;
}

/* The register block R into the signal context uc. */
static inline void to_uc(reg_t *R, void *uc) {
  reg_t *r = UC_REGS(uc);

  for (int i = 0; i < 15; i++)
    r[i] = R[i];
  r[15] = R[15] & ~1u;
  r[16] = (r[16] & ~(TFLAG | USER_FLAGS)) | ((R[15] & 1) << 5) |
          (R[16] & USER_FLAGS);
}

/* The record with the VFP and NEON registers in uc_regspace: its body, and the
 * size of that. */
static inline char *fp_area(void *uc, u32 *size) {
  char *p = (char *)uc + 232;

  for (char *e = p + 512; p + 8 <= e && *(u32 *)p;) {
    if (*(u32 *)p == 0x56465001u) {
      *size = *(u32 *)(p + 4) - 8;
      return p + 8;
    }
    p += *(u32 *)(p + 4);
  }

  *size = 0;
  return 0;
}

/* The flags of a thread at its start, from the flags f of the program. */
static inline reg_t start_flags(reg_t f) {
  return f & ~0xfe0ffc20u; /* N, Z, C, V, Q, GE, IT and T cleared */
}

#endif // OSXCROSS_MACHO_RUN_NATIVE_RUNNER_ARCH_ARM_H
