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

/* Helper for macho-run --native: one source for 32-bit ARM, aarch64, x86_64 and
 * i386 (the files arm, arm64, x86_64 and i386 in build/native-runner/). A
 * static Linux program without libc.
 *
 * The loader (src/loader/cpu/native/) starts it with a socket (descriptor 3,
 * SOCK_SEQPACKET). The loader sends the memory of the Mach-O program as memfds
 * (one per mapping, passed with SCM_RIGHTS); the helper maps them at the
 * addresses of the program, installs a seccomp filter and jumps into the
 * program. A system call of the program (anything outside this image) does not
 * run: the filter returns SECCOMP_RET_TRAP, the kernel sends SIGSYS, and the
 * handler passes the registers to the loader and puts the answer back into the
 * interrupted context.
 *
 * The messages are described in protocol.h.
 *
 * This file has the start and the seccomp filter. The others: messages.c (the
 * exchange with the loader), traps.c (system calls and the end of a time
 * slice), threads.c, context.c, faults.c and, for each architecture, arch-*.h.
 * patch-aarch64.c and emulate-*-aarch64.c are for arm64 only. */

#include "helper.h"

/* helper.ld puts it behind the headers. */
__attribute__((section(".interface"),
               used)) static const struct mrun_interface interface_tag = {
    MACHO_RUN_INTERFACE_TAG, MACHO_RUN_INTERFACE};

char shared_table[SHARED_COUNT][SHARED_SIZE] __attribute__((aligned(65536)));
char thread_memory[THREAD_SLOTS][THREAD_MEMORY]
    __attribute__((aligned(THREAD_MEMORY)));

int real_threads; /* real threads (REAL_THREADS) */
u64 lib_start, lib_size;
u64 word_mask;
volatile u32 applied;
u64 slice_us; /* the time slice, 0: no preemption */
int new_slice;
int capturing;
int spin_tries;

struct sock_filter {
  unsigned short code;
  unsigned char jt, jf;
  u32 k;
};

struct sock_fprog {
  unsigned short len;
  struct sock_filter *filter;
};

#define BPF_LD_W_ABS 0x20
#define BPF_JEQ_K 0x15
#define BPF_JGE_K 0x35
#define BPF_RET_K 0x06

/* From here on a system call from outside the image raises SIGSYS, and one of
 * another architecture ends the process. */
static void seccomp_install(void) {
  static struct sock_filter f[12];
  int n = 0;
  u64 lo = (uptr)__base, hi = (uptr)__end;

  /* seccomp_data: nr at 0, arch at 4, instruction_pointer at 8 (low word) and
   * 12 (high word) */
  f[n++] = (struct sock_filter){BPF_LD_W_ABS, 0, 0, 4};
  int kill = n++;

  if (sizeof(uptr) == 8) {
    f[n++] = (struct sock_filter){BPF_LD_W_ABS, 0, 0, 12};
    /* jf: trap, fixed below */
    f[n++] = (struct sock_filter){BPF_JEQ_K, 0, 0, (u32)(lo >> 32)};
  }

  int hiq = n - 1;
  f[n++] = (struct sock_filter){BPF_LD_W_ABS, 0, 0, 8};
  f[n++] = (struct sock_filter){BPF_JGE_K, 0, 0, (u32)lo}; /* jf: trap */
  /* jt: trap, jf: next */
  f[n++] = (struct sock_filter){BPF_JGE_K, 0, 0, (u32)hi};
  f[n++] = (struct sock_filter){BPF_RET_K, 0, 0, 0x7fff0000}; /* ALLOW */
  int trap = n;
  f[n++] = (struct sock_filter){BPF_RET_K, 0, 0, 0x00030000}; /* TRAP */
  f[n++] = (struct sock_filter){BPF_RET_K, 0, 0, 0x80000000}; /* KILL_PROCESS */
  int killi = n - 1;
  f[kill] = (struct sock_filter){BPF_JEQ_K, 0,
                                 (unsigned char)(killi - kill - 1), AUDIT_ARCH};

  if (sizeof(uptr) == 8)
    f[hiq].jf = (unsigned char)(trap - hiq - 1);
  int ge1 = trap - 3, ge2 = trap - 2;
  f[ge1].jf = (unsigned char)(trap - ge1 - 1);
  f[ge2].jt = (unsigned char)(trap - ge2 - 1);
  struct sock_fprog p = {(unsigned short)n, f};

  if (sc(NR_prctl, 38, 1, 0, 0, 0, 0)) /* PR_SET_NO_NEW_PRIVS */
    die(122);
  if (sc(NR_seccomp, 1, 0, (long)&p, 0, 0, 0)) /* SECCOMP_SET_MODE_FILTER */
    die(123);
}

/* Called by _start. Installs the signal handlers, receives the memory of the
 * program from the loader, installs the seccomp filter and jumps into the
 * program. */
void helper_main(void) {
  struct helper_thread *t = SLOT(0);
  struct stack st = {(char *)t + STATE_SIZE, 0, THREAD_MEMORY - STATE_SIZE};
  /* SA_SIGINFO | SA_ONSTACK | SA_RESTORER. The handlers block SIGALRM: the end
   * of a slice must not interrupt a handler that waits for the loader. */
  struct ksigaction action = {(uptr)on_sigsys,
                              4 | 0x08000000 | 0x04000000,
                              (uptr)mrun_restorer,
                              {1ul << (SIGALRM - 1)}};
  struct ksigaction alarm_action = {
      (uptr)on_alarm, 4 | 0x08000000 | 0x04000000, (uptr)mrun_restorer, {0}};
  struct ksigaction fault_action = {(uptr)on_fault,
                                    4 | 0x08000000 | 0x04000000,
                                    (uptr)mrun_restorer,
                                    {1ul << (SIGALRM - 1)}};
  /* The signals of the terminal reach the whole process group. The loader
   * decides what they do; it ends the helper when it ends itself. */
  static const uptr ign[5] = {1 /* SIG_IGN */, 0, 0, 0, 0};
  static const int faults[] = {4 /* SIGILL */, 5 /* SIGTRAP */, 7 /* SIGBUS */,
                               8 /* SIGFPE */, 11 /* SIGSEGV */};

  t->sock = FD_SOCK;
  t->claimed = 1;
  t->report.tid = (u64)sc(NR_gettid, 0, 0, 0, 0, 0, 0);
  if (sc(NR_sigaltstack, (long)&st, 0, 0, 0, 0, 0) ||
      sc(NR_sigaction, SIGSYS, (long)&action, 0, 8, 0, 0) ||
      sc(NR_sigaction, SIGALRM, (long)&alarm_action, 0, 8, 0, 0))
    die(124);
  for (unsigned i = 0; i < sizeof faults / sizeof faults[0]; i++)
    if (sc(NR_sigaction, faults[i], (long)&fault_action, 0, 8, 0, 0))
      die(124);
#if defined(__aarch64__)
  fault_action.handler = (uptr)on_undefined_insn;
  if (sc(NR_sigaction, 4 /* SIGILL */, (long)&fault_action, 0, 8, 0, 0))
    die(124);
#endif
  sc(NR_sigaction, 1 /* SIGHUP */, (long)ign, 0, 8, 0, 0);
  sc(NR_sigaction, 2 /* SIGINT */, (long)ign, 0, 8, 0, 0);
  sc(NR_sigaction, 3 /* SIGQUIT */, (long)ign, 0, 8, 0, 0);
  /* the kernel reaps the copies of fork */
  sc(NR_sigaction, 17 /* SIGCHLD */, (long)ign, 0, 8, 0, 0);
  /* The loader stops the helper with SIGSTOP when the program stops. By its
   * default action a stop signal would also stop the helper of a program that
   * handles or ignores it, and nothing would continue it. */
  sc(NR_sigaction, 20 /* SIGTSTP */, (long)ign, 0, 8, 0, 0);
  sc(NR_sigaction, 21 /* SIGTTIN */, (long)ign, 0, 8, 0, 0);
  sc(NR_sigaction, 22 /* SIGTTOU */, (long)ign, 0, 8, 0, 0);
  /* PR_SET_PDEATHSIG, SIGKILL: no helper without its loader */
  sc(NR_prctl, 1, 9, 0, 0, 0, 0);
  {
    unsigned char set[128];
    long k = sc(NR_sched_getaffinity, 0, sizeof set, (long)set, 0, 0, 0),
         cpus = 0;

    for (long i = 0; i < k; i++)
      for (int b = 0; b < 8; b++)
        cpus += set[i] >> b & 1;
/* see spinTries in loader/cpu/native/channel.cpp */
#if defined(__x86_64__) || defined(__i386__)
    spin_tries = cpus > 1 ? 200 : 0;
#endif
    (void)cpus;
  }
  while (!receive_message(t))
    ;
  /* Take the start state of the program (FP registers and so on) the way a
   * signal sees it. */
  capturing = 1;
  sc(NR_kill, sc(NR_getpid, 0, 0, 0, 0, 0, 0), SIGALRM, 0, 0, 0, 0);
  if (capturing)
    die(125);
  seccomp_install();
  mrun_jump(t->report.regs);
}
