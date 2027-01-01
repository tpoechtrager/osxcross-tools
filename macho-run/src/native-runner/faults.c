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

/* Faults and undefined instructions, and what arm64_32 and arm64e programs
 * need.
 *
 * A fault of the program (SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP) goes to the
 * loader, which may answer with the registers of a signal handler of the
 * program. A fault of the helper's own code ends the helper with the signal. On
 * aarch64 the handler of SIGILL first tries to execute the instruction itself
 * (emulate-aarch64.h) and then to replace it (patch-aarch64.h). The loader does
 * not see that, only a fault of an access to memory. */

#include "helper.h"

/* The access of a SIGSEGV or SIGBUS: 1 read, 2 write, 3 instruction fetch, 0
 * not known. x86_64: bit 1 of the page fault error code
 * (uc_mcontext.gregs[REG_ERR]); aarch64: the class and WnR (bit 6) of the ESR
 * in the esr_context record (magic 0x45535201) of uc_mcontext.__reserved. */
static u64 fault_access(int sig, void *uc) {
  if (sig != SIGSEGV && sig != 7) /* SIGBUS */
    return 0;
#if defined(__x86_64__)
  return UC_REGS(uc)[19] & 2 ? 2 : 1;
#elif defined(__aarch64__)
  for (char *p = (char *)uc + 0x1d0, *e = p + 4096; p + 16 <= e && *(u32 *)p;
       p += *(u32 *)(p + 4))
    if (*(u32 *)p == 0x45535201u) {
      const u64 esr = *(u64 *)(p + 8);

      /* class 0x20: instruction abort, which has no WnR */
      if ((esr >> 26 & 0x3f) == 0x20)
        return 3;
      return esr & 0x40 ? 2 : 1;
    }
  return 0;
#else
  (void)uc;
  return 0;
#endif
}

/* Puts what the loader wants to know about the signal into the report of t. */
static void record_fault(struct helper_thread *t, int sig, void *info,
                         void *uc) {
  t->report.fault_signal = (u64)sig;
  t->report.fault_code = (u64)(long)*(int *)((char *)info + 8);
  /* si_addr */
  t->report.fault_address =
      (u64) * (uptr *)((char *)info + (sizeof(uptr) == 8 ? 16 : 12));
  t->report.access = fault_access(sig, uc);
}

#if defined(__aarch64__)
/* The registers in uc as the emulation (emulate-aarch64.h) reads and writes
 * them. */
static struct mrun_state emulation_state(struct helper_thread *t, void *uc) {
  reg_t *r = UC_REGS(uc);
  u32 size;
  char *fp = fp_area(uc, &size);
  /* fpsr and fpcr are in front of v0 */
  struct mrun_state state = {r,
                             fp ? (uint64_t (*)[2])(fp + 8) : 0,
                             fp ? (uint32_t *)fp : 0,
                             fp ? (uint32_t *)(fp + 4) : 0,
                             (uint64_t *)&r[CTX_FLAGS],
                             (uint64_t *)&r[S_PC],
                             &t->pstate_bits};
  return state;
}

/* INSN at the pc of UC needs an aligned address on this CPU. Returns 1 when
 * that is dealt with: the instruction is done, or its fault was reported. */
static int do_unaligned(struct helper_thread *t, u32 insn, void *info,
                        void *uc) {
  struct mrun_state state = emulation_state(t, uc);
  uint64_t where;

  /* The handler of SIGBUS has it blocked, and an access behind the end of a
   * file raises it again: blocked, that ends the helper. */
  static const u64 bus = 1ull << (7 /* SIGBUS */ - 1);

  sc(NR_sigprocmask, 1 /* SIG_UNBLOCK */, (long)&bus, 0, 8, 0, 0);

  switch (emulate_unaligned(insn, &state, &t->exclusive, &where)) {
  case MRUN_DONE:
    UC_REGS(uc)
    [S_PC] += 4;
    return 1;
  case MRUN_FAULT:
    t->report.fault_address = where;
    interrupted(t, uc, info, TRAP_FAULT);
    return 1;
  default:
    return 0;
  }
}
#endif

/* A fault: SIGSEGV, SIGBUS, SIGILL, SIGFPE or SIGTRAP. One of the program goes
 * to the loader. */
void on_fault(int sig, void *info, void *uc) {
  struct helper_thread *t = CURRENT_THREAD();

#if defined(__x86_64__)
  if (finish_direct(t, sig, uc))
    return;
#endif

#if defined(__aarch64__)
  uptr pc = UC_REGS(uc)[S_PC];

  /* A fault of an access routine: on_undefined_insn reports it. A signal that
   * was sent while the pc is there is none, and the routine must go on: its
   * store may be done, and the program would repeat the instruction. */
  if (pc >= (uptr)access_begin && pc < (uptr)access_end &&
      *(int *)((char *)info + 8) > 0) {
    record_fault(t, sig, info, uc);
    UC_REGS(uc)
    [S_PC] = (uptr)access_failed;
    return;
  }
#endif

  /* An si_code that is not positive: sent with kill. The helper needs its
   * handler for the next ud2 of mrun_direct_call. */
  if (in_helper(uc) && *(int *)((char *)info + 8) <= 0)
    return;

  /* the default action: the fault happens again and ends the helper */
  if (in_helper(uc)) {
    uptr dfl[5] = {0, 0, 0, 0, 0}; /* a struct ksigaction with SIG_DFL */

    sc(NR_sigaction, sig, (long)dfl, 0, 8, 0, 0);
    return;
  }

#if defined(__aarch64__)
  if (*(int *)((char *)info + 8) > 0) {
    reg_t *r = UC_REGS(uc);
    uint32_t insn = 0;
    uint64_t site;

    /* A fault in a stub is that of the instruction, which the emulation
     * reports. It cannot run here, where a second fault with the same signal
     * would end the helper. The first word of the stub is the instruction: it
     * raises SIGILL. Only a CPU that has the instruction faults at that word
     * itself. */
    if (patch_original(pc, &insn, &site))
      r[S_PC] = site;
    else if (patch_leave((uint64_t *)r, (uint64_t *)&r[S_PC],
                         (uint64_t *)&r[CTX_FLAGS], 1) == PATCH_BEFORE)
      return;

    if (sig == 7 /* SIGBUS */ &&
        *(int *)((char *)info + 8) == 1 /* BUS_ADRALN */) {
      uint64_t word = insn;

      if ((r[S_PC] != pc || access_load4(pc, &word) == ACCESS_DONE) &&
          do_unaligned(t, (u32)word, info, uc))
        return;
    }
  } else {
    leave_stub(uc);
  }
#endif

  record_fault(t, sig, info, uc);
  interrupted(t, uc, info, TRAP_FAULT);
}

/* arm64_32 (ADDR32): the processors of the watches take 32-bit addresses, and
 * code such as Clang's for an indirect goto branches to a register with garbage
 * in its upper half. Here the fetch from that address faults: continue at the
 * lower half, where all of the program is. Every other fault goes to the loader
 * as with the other programs. */
#if defined(__aarch64__)
static void on_segv(int sig, void *info, void *uc) {
  reg_t *r = UC_REGS(uc);
  /* si_addr; the top byte may be cleared */
  u64 pc = r[32], addr = *(u64 *)((char *)info + 16),
      tbi = 0x00ffffffffffffffull;

  if (pc >> 32 && (addr & tbi) == (pc & tbi) &&
      (pc < (uptr)__base || pc >= (uptr)__end)) {
    r[32] = pc & 0xffffffffull;
    return;
  }
  on_fault(sig, info, uc);
}

void addr32_install(void) {
  struct ksigaction action = {(uptr)on_segv,
                              4 | 0x08000000 | 0x04000000,
                              (uptr)mrun_restorer,
                              {1ul << (SIGALRM - 1)}};

  if (sc(NR_sigaction, SIGSEGV, (long)&action, 0, 8, 0, 0))
    die(124);
}

/* SIGILL of the program: an instruction that this CPU lacks, or one that no CPU
 * has. */
void on_undefined_insn(int sig, void *info, void *uc) {
  struct helper_thread *t = CURRENT_THREAD();
  reg_t *r = UC_REGS(uc);
  struct mrun_state state = emulation_state(t, uc);
  uint64_t insn, site = r[S_PC];
  uint32_t word;
  int code = *(int *)((char *)info + 8), from_stub = 0;

  /* An si_code that is not positive: sent with kill, not raised by the
   * instruction at pc. */
  if (in_helper(uc) || code <= 0) {
    on_fault(sig, info, uc);
    return;
  }

  /* From on_fault: the instruction has faulted in a stub. Its word in the
   * program is the branch to the stub, and going there again would never end.
   */
  if (patch_original(site, &word, &site)) {
    from_stub = 1;
    insn = word;
    r[S_PC] = site;
  } else if (access_load4(site, &insn) != ACCESS_DONE) {
    on_fault(sig, info, uc);
    return;
  }

  /* A CPU with FEAT_FPAC raises SIGILL for a signature that is wrong. Linux
   * then reports ILL_ILLOPN, and ILL_ILLOPC for an instruction that the CPU
   * lacks. */
  if (code == 2 /* ILL_ILLOPN */ && a64_is_pauth(a64_decode((u32)insn))) {
    on_fault(sig, info, uc);
    return;
  }

  switch (emulate_insn((u32)insn, &state)) {
  case MRUN_UNKNOWN:
    if (!patch_replaced((u32)insn, site))
      on_fault(sig, info, uc);
    return;
  case MRUN_DONE:
    r[S_PC] += 4;
    /* fall through */
  case MRUN_JUMP:
    patch_count(&patch_counters->emulated[a64_decode((u32)insn)]);
    if (!from_stub && code == 1 /* ILL_ILLOPC */ && patch_seen(site))
      patch_insn((u32)insn, site);
    return;
  case MRUN_FAULT: /* on_fault has recorded it */
    if (t->report.fault_signal == 7 && t->report.fault_code == 1 &&
        do_unaligned(t, (u32)insn, info, uc))
      return;
    break;
  case MRUN_SP_ALIGN:           /* as Linux reports it */
    t->report.fault_signal = 7; /* SIGBUS */
    t->report.fault_code = 1;   /* BUS_ADRALN */
    t->report.fault_address = r[S_SP];
    t->report.access = 1;
    break;
  }

  interrupted(t, uc, info, TRAP_FAULT);
}

/* arm64e (PTRAUTH_OFF): the program has unsigned pointers, so its instructions
 * of pointer authentication must do nothing. PR_PAC_SET_ENABLED_KEYS came with
 * Linux 5.13. It fails with EINVAL on older kernels, but also where nothing is
 * to be done: when the kernel has the keys off (arm64.nopauth), and on a CPU
 * without pointer authentication. Then look at what the instructions do. */
static volatile int pac_undefined;

static void on_pac_probe(int sig, void *info, void *uc) {
  (void)sig;
  (void)info;
  pac_undefined = 1;
  UC_REGS(uc)
  [32] += 4;
}

/* Signs P with each key: 0 when no instruction changes it. The instructions are
 * undefined without FEAT_PAuth, as blraa and retab are. */
static int pac_signs(u64 p) {
  register u64 x0 __asm__("x0");
  register u64 x1 __asm__("x1") = p >> 3;
  int changed = 0;

#define PAC(insn)                                                              \
  x0 = p;                                                                      \
  __asm__ volatile(".inst " insn : "+r"(x0) : "r"(x1));                        \
  changed |= x0 != p
  PAC("0xdac10020"); /* pacia x0, x1 */
  PAC("0xdac10420"); /* pacib x0, x1 */
  PAC("0xdac10820"); /* pacda x0, x1 */
  PAC("0xdac10c20"); /* pacdb x0, x1 */
#undef PAC
  return changed;
}

void ptrauth_off(void) {
  struct ksigaction action = {(uptr)on_pac_probe,
                              4 | 0x08000000 | 0x04000000,
                              (uptr)mrun_restorer,
                              {0}},
                    old;
  int off = sc(NR_prctl, 60 /* PR_PAC_SET_ENABLED_KEYS */,
               15 /* IA, IB, DA, DB */, 0, 0, 0, 0) == 0;

  if (off && sc(NR_prctl, 61 /* PR_PAC_GET_ENABLED_KEYS */, 0, 0, 0, 0, 0) != 0)
    die(119);
  if (sc(NR_sigaction, 4 /* SIGILL */, (long)&action, (long)&old, 8, 0, 0))
    die(124);
  /* A signature can be 0, but hardly those of 16 pointers with four keys. */
  for (u64 p = 0x10000; p < 0x20000 && !pac_undefined; p += 0x1000)
    if (pac_signs(p) && !pac_undefined)
      die(119);
  if (sc(NR_sigaction, 4, (long)&old, 0, 8, 0, 0))
    die(124);
  if (pac_undefined)
    die(118);
}
#else
void addr32_install(void) {}

void ptrauth_off(void) {}
#endif
