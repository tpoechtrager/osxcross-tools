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

/* Saving and restoring the state of a thread, and the timer of the time slice.
 *
 * A context is what the register block does not hold: the segment registers,
 * the flags that a program cannot set (the block has the others) and the FP and
 * SIMD registers (slot 0: the state at the start of the program, for new
 * threads). The loader keeps the contexts of the threads that do not run; the
 * helper keeps one slot for each. The time slice is a one-shot timer (SIGALRM)
 * that the helper arms when a slice starts (see resume).
 */

#include "helper.h"

/* The contexts: the general registers and flags of the interrupted thread, and
 * its FP state. */
static struct context {
  reg_t regs[CTX_REGS];
  u32 fp_size;
  u32 pstate_bits; /* of struct helper_thread */
#if defined(__x86_64__)
  /* mrun_set_tp: the kernel keeps it per host thread, green threads take it
   * with them */
  reg_t gsbase;
#elif !defined(__i386__)
  reg_t tp; /* the same for the thread register of ARM (pthread-stubs.c) */
#endif
  char fp[CTX_FP] __attribute__((aligned(64)));
} contexts[CONTEXT_SLOTS] __attribute__((aligned(64)));

/* Copies n bytes, whole words only, from s to d: memcpy without libc. */
static void copy(void *d, const void *s, uptr n) {
  uptr *dw = d;
  const uptr *sw = s;

  for (n /= sizeof(uptr); n; n--)
    *dw++ = *sw++;
}

#if defined(__aarch64__)
#define GET_TP(v) __asm__ volatile("mrs %0, tpidr_el0" : "=r"(v))
#define SET_TP(v) __asm__ volatile("msr tpidr_el0, %0" : : "r"(v))
#elif defined(__arm__)
#define GET_TP(v) __asm__ volatile("mrc p15, 0, %0, c13, c0, 2" : "=r"(v))
#define SET_TP(v) __asm__ volatile("mcr p15, 0, %0, c13, c0, 2" : : "r"(v))
#endif

/* Saves the context of the thread that is interrupted in uc into slot 'slot',
 * and restores it from there. */
void ctx_save(void *uc, u64 slot) {
  struct context *c = &contexts[slot];
  u32 size;
  char *fp = fp_area(uc, &size);

  if (size > CTX_FP)
    die(125);
  copy(c->regs, UC_REGS(uc), sizeof c->regs);
  c->fp_size = size;
  c->pstate_bits = CURRENT_THREAD()->pstate_bits;
#if defined(__x86_64__)
  sc(NR_arch_prctl, 0x1004, (long)&c->gsbase, 0, 0, 0, 0); /* ARCH_GET_GS */
#elif defined(GET_TP)
  GET_TP(c->tp);
#endif
  if (fp)
    copy(c->fp, fp, size);
}

void ctx_restore(void *uc, u64 slot) {
  struct context *c = &contexts[slot];
  u32 size;
  char *fp = fp_area(uc, &size);

  /* a slot that was never saved, or not a context of this CPU state */
  if (size != c->fp_size)
    die(125);
  copy(UC_REGS(uc), c->regs, sizeof c->regs);
  CURRENT_THREAD()->pstate_bits = c->pstate_bits;
  if (fp)
    copy(fp, c->fp, size);
#if defined(__x86_64__)
  sc(NR_arch_prctl, 0x1001, (long)c->gsbase, 0, 0, 0, 0); /* ARCH_SET_GS */
#elif defined(SET_TP)
  SET_TP(c->tp);
#endif
}

/* The start state of the program (slot 0), for the threads that start later: no
 * general registers, no flags set, the FP state of a new process. */
void ctx_start(void *uc) {
  struct context *c = &contexts[0];

  ctx_save(uc, 0);
  c->regs[CTX_FLAGS] = start_flags(c->regs[CTX_FLAGS]);
  c->pstate_bits = 0;
  for (int i = 0; i < CTX_REGS; i++)
    if (i != CTX_FLAGS && !CTX_KEEP(i))
      c->regs[i] = 0;
#if defined(__x86_64__)
  c->gsbase = 0;
#elif defined(SET_TP)
  c->tp = 0;
#endif
}

/* The time slice is a one-shot timer. A SIGALRM that fired while the loader
 * worked is still pending (the handlers block it). It belongs to the slice that
 * ended: take it away before the next slice starts. */
void drop_alarm(void) {
  static const u64 alrm = 1ull << (SIGALRM - 1);
  static const uptr ts[2];

  sc(NR_sigtimedwait, (long)&alrm, 0, (long)ts, 8, 0, 0);
}

/* Stops the timer of the time slice. */
void timer_disarm(void) {
  static const uptr zero[4];

  sc(NR_setitimer, 0, (long)zero, 0, 0, 0, 0);
  drop_alarm();
}
