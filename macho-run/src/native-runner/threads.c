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

/* Starting and ending threads and processes, and what a thread does without
 * the loader: futex waits, direct calls.
 *
 * With real threads (REAL_THREADS) every thread of the program is a thread of
 * this process with a channel of its own, and a message that has operations
 * carries a sequence number (the third word of the header): threads apply the
 * operations in the order of the numbers. mrun_fwait, mrun_fwake, mrun_tyield
 * and mrun_texit do not go to the loader: the handler runs futex and
 * sched_yield itself, and a thread that ends clears and wakes its tid word,
 * tells the loader and exits.
 *
 * thread_suspend: the loader stops a thread that runs with SIGALRM and leaves
 * its message unanswered. A thread in a futex wait stays there: its record in
 * the shared table says so and has its registers, and the thread looks at the
 * loader's request before it goes on (struct record). */

#include "helper.h"

/* For the slots of the threads and their sockets: spawn, the end of a thread
 * and a fork, whose child closes what it finds there. Taken before patch_lock.
 */
static int spawn_lock;

void threads_lock(void) {
  while (__atomic_exchange_n(&spawn_lock, 1, __ATOMIC_ACQUIRE))
    sc(NR_sched_yield, 0, 0, 0, 0, 0, 0);
}

void threads_unlock(void) {
  __atomic_store_n(&spawn_lock, 0, __ATOMIC_RELEASE);
}
/* the highest slot in use so far */
static struct helper_thread *last_slot = SLOT(0);
/* that of this process if it is such a child */
static int own_life = -1;

static void ctx_jump_child(void *arg);

/* Starts a thread of the program with the channel sock, at pc with the stack sp
 * and the arguments a0 and a1; record_number is that of its record in the
 * shared table. Returns 1 when the thread cannot be started. */
int spawn(int sock, u64 pc, u64 sp, u64 a0, u64 a1, u64 record_number) {
  struct helper_thread *c = 0;

  threads_lock();
  for (int i = 1; i < THREAD_SLOTS && !c; i++) {
    struct helper_thread *h = SLOT(i);

    /* Free: never used, or the thread has ended. */
    if (!h->claimed || !h->alive)
      c = h;
  }

  if (!c)
    die(126);
  c->claimed = 1;
  c->sock = sock;
  c->alive = 1;
  if (c > last_slot)
    last_slot = c;
  c->cur_uc = 0;
  c->spawn_failed = 0;
  c->pstate_bits = 0;
  /* not those of the thread that had the slot before */
  c->waited = 0;
#if defined(__aarch64__)
  c->exclusive.size = 0;
#endif
  c->record = (struct record *)shared_table[record_number];
  for (int i = 0; i < REGS; i++)
    c->report.regs[i] = 0;
  c->report.regs[S_PC] = pc;
  c->report.regs[S_SP] = sp;
  c->report.regs[S_A0] = a0;
  c->report.regs[S_A0 + 1] = a1;
  /* CLONE_VM | CLONE_FS | CLONE_FILES | CLONE_SIGHAND | CLONE_THREAD |
   * CLONE_SYSVSEM | CLONE_CHILD_CLEARTID */
  long r = mrun_clone(
      0x100 | 0x200 | 0x400 | 0x800 | 0x10000 | 0x40000 | 0x200000,
      (char *)c + THREAD_MEMORY - 256, (void *)&c->alive, ctx_jump_child, c);
  if (r < 0) {
    c->claimed = 0;
    /* the loader's thread for the channel sees the end of it */
    sc(NR_close, sock, 0, 0, 0, 0, 0);
  }

  threads_unlock();
  return r < 0;
}

/* The child of a fork, a copy of this process with only the thread T, which is
 * in the handler of a system call: its registers and FP state, the signal
 * handlers and the contexts are those of the parent, and the seccomp filter is
 * inherited. The memory of the program is still the parent's: the loader of the
 * child sends its own mappings over SOCK, the new channel, before it lets the
 * program go on.
 * The loader is not the parent of this process, so PR_SET_PDEATHSIG does not
 * work. LIFE is the read end of a pipe whose write end only the loader has.
 * When the loader ends, the kernel closes it and sends the signal of F_SETSIG.
 */
void fork_child(struct helper_thread *t, int sock, int life) {
  char c;

  for (struct helper_thread *h = SLOT(0); h <= last_slot;
       h = (struct helper_thread *)((char *)h + THREAD_MEMORY)) {
    if (h->claimed && h->sock >= 0)
      sc(NR_close, h->sock, 0, 0, 0, 0, 0);
    if (h != t)
      h->claimed = 0;
  }

  if (own_life >= 0) /* the parent's */
    sc(NR_close, own_life, 0, 0, 0, 0, 0);
  own_life = life;
  t->sock = sock;
  t->report.tid = (u64)sc(NR_gettid, 0, 0, 0, 0, 0, 0);
  applied = 0;
  spawn_lock = 0;
  patch_unlock_child();
  new_slice = 1; /* timers are not inherited */

  sc(NR_fcntl, life, 8 /* F_SETOWN */, (long)t->report.tid, 0, 0, 0);
  sc(NR_fcntl, life, 10 /* F_SETSIG */, 9 /* SIGKILL */, 0, 0, 0);
  if (sc(NR_fcntl, life, 4 /* F_SETFL */,
         020000 | 04000 /* O_ASYNC | O_NONBLOCK */, 0, 0, 0))
    die(124);
  /* the loader ended before the signal was set up */
  if (!sc(NR_read, life, (long)&c, 1, 0, 0, 0))
    die(120);
}

/* Around a futex wait, see struct record. */
static void wait_begin(struct record *record, const reg_t *r) {
  for (int i = 0; i < REGS; i++)
    record->regs[i] = r[i];
  __atomic_store_n(&record->head.waiting, 1, __ATOMIC_SEQ_CST);
}

/* Returns whether the loader wants the thread stopped now. */
static int wait_end(struct record *record) {
  __atomic_store_n(&record->head.waiting, 0, __ATOMIC_SEQ_CST);
  return __atomic_load_n(&record->head.stop, __ATOMIC_SEQ_CST) != 0;
}

/* The futex call of mrun_fwait, for at most US microseconds, or without a limit
 * if all bits of a word are set. */
static long futex_wait(const reg_t *r, u64 us) {
  uptr ts[2] = {(uptr)us / 1000000, (uptr)us % 1000000 * 1000};

  return sc(NR_futex, (long)(r[S_A0] & word_mask), 0, (u32)r[S_A0 + 1],
            us == word_mask ? 0 : (long)ts, 0, 0);
}

#if defined(__x86_64__)
_Static_assert(__builtin_offsetof(struct record, head.mask) == DIRECT_MASK,
               "mrun_direct_call");
_Static_assert(sizeof(struct record) <= DIRECT_LISTENING, "mrun_direct_call");
_Static_assert(DIRECT_ASK + sizeof(reg_t[REGS]) <= DIRECT_ANSWER,
               "mrun_direct_call");
_Static_assert(DIRECT_MOVED + sizeof(u32) <= SHARED_SIZE - 2 * sizeof(u32),
               "PROGRAM_PID is behind it");
#endif

/* mrun_fwait(address, value, microseconds or -1): 0 woken, 1 timeout, 2 value
 * differs. Not the private futex of the process: the kernel wakes the tid
 * word of a thread that ends with a shared one, and the program's memory is a
 * shared mapping. mrun_fwait_sig: the SIGALRM of the loader ends the
 * wait (on_alarm ignores it here), and the call goes to the loader, which
 * says whether the program has a signal to take (3) or the wait goes on (4).
 */
static int futex_wait_call(struct helper_thread *t, reg_t *r, u64 num) {
  static const u64 alrm = 1ull << (SIGALRM - 1);
  u64 us = r[S_A0 + 2] & word_mask;
  long k;
  int stop;

  wait_begin(t->record, r);
  if (num == CALL_THREAD_WAIT_SIGNAL) {
    /* Most waits for a mutex end within microseconds: they do without the two
     * calls for the signal mask. */
    const u64 first = us < 100 ? us : 100;

    k = futex_wait(r, first);
    if (k == -110) {
      u64 pending = 0;

      sc(NR_sigpending, (long)&pending, 8, 0, 0, 0, 0);
      sc(NR_sigprocmask, 1 /* SIG_UNBLOCK */, (long)&alrm, 0, 8, 0, 0);
      if (pending & alrm)
        k = -4;
      else if (us > first)
        k = futex_wait(r, us == word_mask ? us : us - first);
      sc(NR_sigprocmask, 0 /* SIG_BLOCK */, (long)&alrm, 0, 8, 0, 0);
    }
  } else {
    k = futex_wait(r, us);
  }

  stop = wait_end(t->record);
  if (num == CALL_THREAD_WAIT_SIGNAL && k == -4)
    return 0;
  /* ETIMEDOUT, EAGAIN; a signal or a bad address ends the wait */
  r[S_RET] = k == -110 ? 1 : k == -11 ? 2 : 0;
  return stop ? 2 : 1;
}

#if defined(__x86_64__)
/* mrun_direct(function), see mrun-interface.h: the address of the function, or
 * 0 for a number that the helper does not know. */
static void direct_function(reg_t *r) {
  static void *const functions[] = {
      [MRUN_DIRECT_CLOCK] = mrun_direct_clock,
      [MRUN_DIRECT_WAKE] = mrun_direct_wake,
      [MRUN_DIRECT_YIELD] = mrun_direct_yield,
      [MRUN_DIRECT_PID] = (void *)&PROGRAM_PID,
      [MRUN_DIRECT_CALL] = mrun_direct_call,
      [MRUN_DIRECT_BARRIER] = mrun_direct_barrier,
  };

  r[S_RET] = r[S_A0] < sizeof functions / sizeof *functions
                 ? (reg_t)(uptr)functions[r[S_A0]]
                 : 0;
}
#endif

/* mrun_texit(tid): the thread ends. The program does not use its stack any more
 * (the handler runs on the signal stack), so the word *tid can be cleared and
 * its waiters woken now. */
__attribute__((noreturn)) static void end_thread(struct helper_thread *t,
                                                 reg_t *r) {
  u64 tid = r[S_A0] & word_mask;

  if (tid) {
    __atomic_store_n((volatile u32 *)tid, 0, __ATOMIC_RELEASE);
    sc(NR_futex, (long)tid, 1, 0x7fffffff, 0, 0, 0);
  }

  t->report.kind = TRAP_THREAD_EXIT;
  for (int i = 0; i < REGS; i++)
    t->report.regs[i] = r[i];
  send_all(t, &t->report, sizeof t->report);
  /* a fork of another thread sees the socket in its slot or not at all */
  threads_lock();
  int sock = t->sock;

  t->sock = -1;
  sc(NR_close, sock, 0, 0, 0, 0, 0);
  threads_unlock();
  for (;;)
    sc(NR_exit, 0, 0, 0, 0, 0, 0);
}

/* Real threads: the calls of the runtime that the helper does itself. Returns 1
 * when REGS holds the result, 2 when the loader also wants the thread stopped,
 * 0 when the call is one for the loader. */
int local_call(struct helper_thread *t, reg_t *r) {
  u64 num = r[S_NUM] & word_mask;

  if (num == CALL_THREAD_WAIT || num == CALL_THREAD_WAIT_SIGNAL)
    return futex_wait_call(t, r, num);

  if (num ==
      CALL_THREAD_WAKE) { /* mrun_fwake(address, n or -1): the number woken */
    long n =
        word_mask == 0xffffffffull ? (long)(int)r[S_A0 + 1] : (long)r[S_A0 + 1];
    long k = sc(NR_futex, (long)(r[S_A0] & word_mask), 1,
                n < 0 || n > 0x7fffffff ? 0x7fffffff : n, 0, 0, 0);

    r[S_RET] = k < 0 ? 0 : (reg_t)k;
    return 1;
  }

  if (num == CALL_THREAD_YIELD) { /* mrun_tyield */
    sc(NR_sched_yield, 0, 0, 0, 0, 0, 0);
    return 1;
  }

  /* mrun_clock(kind): nanoseconds of the Linux clock KIND (0 to 3, as the
   * loader). Low word in the result register, the high word of a 32-bit ARM
   * program in the second argument register. */
  if (num == CALL_CLOCK) {
    uptr ts[2];
    u64 ns = 0;

    if (sc(NR_clock_gettime, (long)(r[S_A0] & word_mask), (long)ts, 0, 0, 0,
           0) == 0)
      ns = (u64)ts[0] * 1000000000ull + ts[1];
    r[S_RET] = (reg_t)ns;
    if (sizeof(reg_t) == 4)
      r[S_A0 + 1] = (reg_t)(ns >> 32);
    return 1;
  }

#if defined(__x86_64__)
  if (num == CALL_DIRECT) { /* mrun_direct(function) */
    direct_function(r);
    return 1;
  }
#endif

  if (num == CALL_THREAD_EXIT)
    end_thread(t, r);

  return 0;
}

#if defined(__i386__)
/* mrun_set_tp(base, slot): %gs of the thread points at BASE (Darwin's thread
 * data). Every slot of the runtime's thread table has a descriptor of its own
 * in the LDT, which all threads share: the selector in %gs is the thread's, so
 * it follows the thread when the green threads take turns. */
void set_tp(reg_t *r, void *uc) {
  /* flags: seg_32bit, limit_in_pages, useable */
  struct {
    u32 entry, base, limit, flags;
  } d = {r[S_A0 + 1], r[S_A0], 0xfffff, 1 | 0x10 | 0x40};
  /* modify_ldt, write */
  long k = d.entry < 8192 ? sc(123, 0x11, (long)&d, sizeof d, 0, 0, 0) : -22;

  if (k == 0)
    UC_REGS(uc)
  [0] = d.entry << 3 | 7; /* the LDT, privilege 3 */
  r[S_RET] = (reg_t)k;
}
#elif defined(__x86_64__)
/* mrun_set_tp(base, slot): the base of %gs of the thread is BASE (Darwin's
 * thread data). The kernel keeps it per host thread; ctx_save and ctx_restore
 * carry it when green threads take turns. With real threads the result is the
 * address of the signal mask in the record of the thread. */
void set_tp(reg_t *r, void *uc) {
  /* ARCH_SET_GS */
  long k = sc(NR_arch_prctl, 0x1001, (long)r[S_A0], 0, 0, 0, 0);

  (void)uc;
  r[S_RET] = k == 0 && real_threads
                 ? (reg_t)(uptr)&CURRENT_THREAD()->record->head.mask
                 : (reg_t)k;
}
#endif

/* SIGALRM in a function of mrun_direct, 1 if the program can stop: the system
 * call is done, and the registers in UC become those after the return. Most
 * signals for a thread that makes one such call after another arrive there. */
int leave_direct(void *uc) {
#if defined(__x86_64__)
  enum { rcx = 14, rsp = 15, rip = 16 };
  reg_t *r = UC_REGS(uc);
  const reg_t pc = r[rip];

  if (pc == (uptr)mrun_direct_call_return) {
    r[rip] = r[rcx];
    return 1;
  }

  if (pc < (uptr)mrun_direct_begin || pc >= (uptr)mrun_direct_end ||
      *(const unsigned char *)pc != 0xc3 /* ret */)
    return 0;
  r[rip] = *(const reg_t *)r[rsp];
  r[rsp] += 8;
  return 1;
#else
  (void)uc;
  return 0;
#endif
}

#if defined(__x86_64__)
/* The ud2 of mrun_direct_call: the loader has the call and answers it through
 * the socket. The answer has all registers. Nothing is sent here, so the call
 * cannot run twice. */
int finish_direct(struct helper_thread *t, int sig, void *uc) {
  if (sig != 4 /* SIGILL */ || UC_REGS(uc)[16] != (uptr)mrun_direct_call_moved)
    return 0;
  t->cur_uc = uc;
  t->waited = 0;
  while (!receive_message(t))
    ;
  resume(t, uc);
  return 1;
}
#endif

/* The first code of a new thread, on its own stack: the signal stack, the
 * default FP control state, then the program. */
static void ctx_jump_child(void *arg) {
  struct helper_thread *t = arg;
  struct stack st = {(char *)t + STATE_SIZE, 0, THREAD_MEMORY - STATE_SIZE};

  static const u64 none;

  /* The thread inherits the signal mask of the thread that started it, which is
   * inside the handler of SIGSYS. */
  if (sc(NR_sigaltstack, (long)&st, 0, 0, 0, 0, 0) ||
      sc(NR_sigprocmask, 2, (long)&none, 0, 8, 0, 0))
    die(124);
  t->report.tid = (u64)sc(NR_gettid, 0, 0, 0, 0, 0, 0);
  __atomic_store_n(&t->record->head.tid, (u32)t->report.tid, __ATOMIC_RELEASE);
#if defined(__aarch64__)
  __asm__ volatile("msr s3_3_c4_c4_0, xzr\n\tmsr s3_3_c4_c4_1, xzr" ::
                       : "memory");
#elif defined(__arm__)
  __asm__ volatile(".fpu vfpv3\n\tmov r0, #0\n\tvmsr fpscr, r0" ::
                       : "r0", "memory");
#else
  {
    static const unsigned csr = 0x1f80;

    __asm__ volatile("fninit\n\tldmxcsr %0" ::"m"(csr) : "memory");
  }
#endif
  mrun_jump(t->report.regs);
}
