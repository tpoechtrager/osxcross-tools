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

/* The program stops for a system call or because its time slice has ended: tell
 * the loader, and go on with its answer. */

#include "helper.h"

/* The loader's answer is in the registers of the signal context: continue the
 * program, and start a slice if one is due. A system call does not start one: a
 * thread that makes calls all the time would keep its turn for ever. A timer
 * that expires while the loader works stays pending and interrupts the program
 * at once. */
void resume(struct helper_thread *t, void *uc) {
  to_uc(t->report.regs, uc);

  if (slice_us && new_slice) {
    uptr val[4] = {0, 0, (uptr)slice_us / 1000000, (uptr)slice_us % 1000000};

    drop_alarm();
    sc(NR_setitimer, 0, (long)val, 0, 0, 0, 0);
    new_slice = 0;
  }
}

/* The program is interrupted in UC (by a system call or the end of the slice):
 * tell the loader, and wait for what it wants to be done. */
void interrupted(struct helper_thread *t, void *uc, void *info, u64 kind) {
  t->cur_uc = uc;
  from_uc(t->report.regs, uc);
#if defined(__x86_64__) || defined(__i386__)
  /* the kernel has put -ENOSYS into rax/eax */
  if (kind == TRAP_SYSCALL)
    t->report.regs[0] = *(unsigned int *)((char *)info + SI_SYSCALL);
#else
  (void)info;
#endif
#if defined(__i386__) || defined(__x86_64__)
  if (kind == TRAP_SYSCALL && t->report.regs[S_NUM] == CALL_THREAD_POINTER) {
    set_tp(t->report.regs, uc);
    to_uc(t->report.regs, uc);
    return;
  }
#endif
  if (kind == TRAP_SYSCALL) {
    u64 num = t->report.regs[S_NUM] & word_mask;

    t->waited = num == CALL_THREAD_WAIT || num == CALL_THREAD_WAIT_SIGNAL ||
                        num == CALL_WAIT
                    ? t->report.regs[S_PC]
                    : 0;
  }

  if (real_threads && kind == TRAP_SYSCALL) {
    int done = local_call(t, t->report.regs);

    if (done == 1) {
      to_uc(t->report.regs, uc);
      return;
    }
    if (done == 2)
      kind = TRAP_STOP;
  }

  if (kind == TRAP_SLICE_END)
    new_slice = 1; /* the one-shot timer is used up */

  t->report.kind = kind;
  send_all(t, &t->report, sizeof t->report);

  while (!receive_message(t))
    ;
  resume(t, uc);
}

#if defined(__aarch64__) || defined(__arm__)
enum { S_NUMBER = sizeof(reg_t) == 8 ? 16 : 12 };

/* The instruction cache of some CPUs, such as the Cortex-A53, is indexed with
 * the virtual address. It only forgets old code when that is invalidated at the
 * address where the program runs it, not in the mapping of the loader. */
static void flush_code(uptr start, uptr size) {
  uptr end = start + size;

  if (end < start)
    return;

#if defined(__arm__)
  sc(NR_cacheflush, (long)start, (long)end, 0, 0, 0, 0);
#else
  uint64_t ctr, data, code;

  __asm__("mrs %0, ctr_el0" : "=r"(ctr));
  data = 4ull << (ctr >> 16 & 15);
  code = 4ull << (ctr & 15);

  /* An address without memory: go on with the next page. */
  for (uint64_t p = start & ~(data - 1); p < end; p += data)
    if (access_clean(p) == ACCESS_FAULT)
      p = (p | 4095) + 1 - data;
  __asm__ volatile("dsb ish");
  for (uint64_t p = start & ~(code - 1); p < end; p += code)
    if (access_invalidate(p) == ACCESS_FAULT)
      p = (p | 4095) + 1 - code;
  __asm__ volatile("dsb ish\n\tisb");
#endif
}
#endif

/* SIGSYS: the program has made a system call. */
void on_sigsys(int sig, void *info, void *uc) {
  (void)sig;
#if defined(__aarch64__) || defined(__arm__)
  if (UC_REGS(uc)[S_NUMBER] == CALL_CACHE_FLUSH)
    flush_code(UC_REGS(uc)[0], UC_REGS(uc)[1]);
#endif
  interrupted(CURRENT_THREAD(), uc, info, TRAP_SYSCALL);
}

/* Whether the thread was interrupted in the code of the helper. */
int in_helper(void *uc) {
  reg_t r[REGS];

  from_uc(r, uc);
  return (r[S_PC] & ~(reg_t)1) >= (uptr)__base &&
         (r[S_PC] & ~(reg_t)1) < (uptr)__end;
}

/* The registers of the program in UC are those of the instruction that a stub
 * stands for, or behind it. */
void leave_stub(void *uc) {
#if defined(__aarch64__)
  reg_t *r = UC_REGS(uc);

  patch_leave((uint64_t *)r, (uint64_t *)&r[S_PC], (uint64_t *)&r[CTX_FLAGS],
              0);
#else
  (void)uc;
#endif
}

/* SIGALRM: the time slice has ended, or the loader interrupts the thread. */
void on_alarm(int sig, void *info, void *uc) {
  (void)sig;

  if (capturing) {
    ctx_start(uc);
    capturing = 0;
    return;
  }

  /* An interruption by the loader that arrives before the program runs (or
   * while a thread starts) is dropped. */
  if (in_helper(uc) && !leave_direct(uc))
    return;

  leave_stub(uc);
  struct helper_thread *t = CURRENT_THREAD();

  if (real_threads && t->record->head.held &&
      t->record->head.held == LAST_SIGNAL && !t->record->head.stop) {
    from_uc(t->report.regs, uc);
    /* the loader could not deliver the signal here, and tries again soon */
    if ((t->report.regs[S_PC] & word_mask) - lib_start < lib_size &&
        t->report.regs[S_PC] != t->waited)
      return;
  }

  interrupted(t, uc, info, TRAP_SLICE_END);
}
