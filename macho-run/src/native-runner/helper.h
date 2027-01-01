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

#ifndef OSXCROSS_MACHO_RUN_NATIVE_RUNNER_HELPER_H
#define OSXCROSS_MACHO_RUN_NATIVE_RUNNER_HELPER_H

/* What the C files of the helper share: types, the records of the threads, the
 * globals and the functions that one file calls in another. */

#include "../macho-runtime/include/mrun-interface.h"
#include "direct-call.h"
#include "protocol.h"

typedef unsigned int u32;
typedef unsigned long long u64;
typedef unsigned long uptr;

#if defined(__arm__)
#include "arch-arm.h"
#elif defined(__aarch64__)
#include "arch-aarch64.h"
#elif defined(__x86_64__)
#include "arch-x86_64.h"
#elif defined(__i386__)
#include "arch-i386.h"
#else
#error "unsupported architecture"
#endif

#if defined(__aarch64__)
#include "patch-aarch64.h"
#else
/* Nothing is replaced in the program. */
static inline void patch_lock(void) {}

static inline void patch_unlock(void) {}

static inline void patch_unlock_child(void) {}

static inline void patch_forget(unsigned long long start,
                                unsigned long long size, int remapped) {
  (void)start, (void)size, (void)remapped;
}
#endif

#define FD_SOCK 3
#define SIGSYS 31
#define SIGALRM 14
#define SIGSEGV 11

/* The system calls of the runtime that the helper answers or looks at
 * (src/loader/guest/call-numbers.h has all of them). */
enum {
  CALL_WAIT = 0x1008,
  CALL_THREAD_WAIT = 0x1011,
  CALL_THREAD_WAKE = 0x1012,
  CALL_THREAD_YIELD = 0x1013,
  CALL_THREAD_EXIT = 0x1014,
  CALL_CLOCK = 0x1016,
  CALL_DIRECT = 0x1020,
  CALL_CACHE_FLUSH = 0x1041,
  CALL_THREAD_POINTER = 0x1070,
  CALL_THREAD_WAIT_SIGNAL = 0x1100,
};

/* Ends the helper with all its threads. The loader reports the exit code. */
__attribute__((noreturn)) static inline void die(int code) {
  for (;;)
    sc(NR_exit_group, code, 0, 0, 0, 0, 0);
}

/* What is declared here is in the same image: the compiler can address it
 * directly. */
#pragma GCC visibility push(hidden)

extern char __base[], __end[];   /* the image of the helper (helper.ld) */
extern void mrun_restorer(void); /* rt_sigreturn, inside the image */
extern void mrun_jump(reg_t *regs) __attribute__((noreturn));
/* clone(flags, stack, ctid) in the image, then FN(ARG) on the new stack in the
 * child. */
extern long mrun_clone(unsigned long flags, void *stack, void *ctid,
                       void (*fn)(void *), void *arg);

/* the memory of one thread: its state at the start, the stack below it (also
 * the signal stack) */
#define THREAD_MEMORY 65536
/* threads at a time: the 4096 of the runtime, one more and some that have
 * ended */
#define THREAD_SLOTS 4104
/* the state of a thread is in the first STATE_SIZE bytes of its memory */
#define STATE_SIZE 8192

/* Real threads: the record of a thread in the shared table. */
struct record {
  struct Shared head;
  /* while head.waiting is set: the registers of the program */
  reg_t regs[REGS];
};

#if defined(__x86_64__)
/* The functions of mrun_direct in helper-x86_64.S, and places in them. */
extern char mrun_direct_begin[], mrun_direct_end[];
extern void mrun_direct_clock(void), mrun_direct_wake(void),
    mrun_direct_yield(void), mrun_direct_barrier(void), mrun_direct_call(void);
extern char mrun_direct_call_return[], mrun_direct_call_moved[];
#endif

/* the loader counts it for each new signal */
#define LAST_SIGNAL (*(volatile u32 *)(shared_table[1] - sizeof(u32)))
/* of the loader, for getpid */
#define PROGRAM_PID (*(volatile int *)(shared_table[1] - 2 * sizeof(u32)))

/* The state of a thread of the helper. Without real threads there is one, slot
 * 0. */
struct helper_thread {
  int sock; /* the channel of the thread to the loader */
  /* the thread that a call of this one was to start does not exist */
  int spawn_failed;
  struct record *record;
  /* in use (a slot is free again when the kernel has cleared its tid word) */
  int claimed;
  /* the pc after the last system call if it was a wait, where a signal can be
   * taken, else 0 */
  reg_t waited;
  /* the context of the signal that is being handled: the interrupted thread */
  void *cur_uc;
  /* 1 while the thread exists; the kernel clears it when the thread has ended
   * (CLONE_CHILD_CLEARTID) */
  volatile u32 alive;
#if defined(__aarch64__)
  struct mrun_exclusive exclusive;
#endif
  /* aarch64: DIT and SSBS of the thread on a CPU without them, see
   * emulate-aarch64.h */
  u32 pstate_bits;
  /* The register block and, behind it, the kind of the message to the loader:
   * one message. */
  struct {
    reg_t regs[REGS];
    u64 kind;
    u64 fault_signal, fault_code, fault_address, access;
    /* of the thread in the host: the loader interrupts this thread for its
     * signals */
    u64 tid;
  } report;
  char message[24 + REGS * 8 + MAX_OPS * 32] __attribute__((aligned(8)));
  char control[MAX_OPS * 4 + 64] __attribute__((aligned(8)));
};
_Static_assert(sizeof(struct helper_thread) <= STATE_SIZE,
               "the signal stack begins at STATE_SIZE");

#define SLOT(i) ((struct helper_thread *)thread_memory[i])
/* The state of the thread that runs a signal handler: the signal stack of a
 * thread is in its memory. */
#define CURRENT_THREAD()                                                       \
  ((struct helper_thread *)((uptr)__builtin_frame_address(0) &                 \
                            ~(uptr)(THREAD_MEMORY - 1)))

struct ksigaction {
  uptr handler;
  uptr flags;
  uptr restorer;
  uptr mask[8 / sizeof(uptr)];
};

struct stack {
  void *sp;
  int flags;
  uptr size;
};

extern char shared_table[SHARED_COUNT][SHARED_SIZE]
    __attribute__((aligned(65536)));
extern char thread_memory[THREAD_SLOTS][THREAD_MEMORY]
    __attribute__((aligned(THREAD_MEMORY)));

/* real threads (REAL_THREADS) */
extern int real_threads;
/* the C library, in which the program takes no signal */
extern u64 lib_start, lib_size;
/* the mask of a word of the program: 0xffffffff for a 32-bit one */
extern u64 word_mask;
/* real threads: the sequence number of the last operations applied */
extern volatile u32 applied;
/* the time slice, 0: no preemption */
extern u64 slice_us;
/* the timer is to start again: the slice ended, or another thread or slice
 * length follows */
extern int new_slice;
/* the helper takes the start state of the program (slot 0) */
extern int capturing;
/* polls of the channel before the helper sleeps in recvmsg; 0 with one CPU */
extern int spin_tries;

/* context.c */
/* Saves the context of the thread that is interrupted in uc into slot 'slot',
 * and restores it from there. */
void ctx_save(void *uc, u64 slot);
void ctx_restore(void *uc, u64 slot);
/* Takes the start state of the program (slot 0) from uc. */
void ctx_start(void *uc);
/* Takes away a SIGALRM that is pending. */
void drop_alarm(void);
/* Stops the timer of the time slice. */
void timer_disarm(void);

/* messages.c */
/* Writes the n bytes at p to the channel of t; ends the helper if it cannot. */
void send_all(struct helper_thread *t, const void *p, uptr n);
/* Applies one message of the loader. Returns 1 when the program is to go on
 * with the registers of the message, 0 when another message follows. */
int receive_message(struct helper_thread *t);

/* threads.c */
/* The lock of the slots of the threads, see threads.c. */
void threads_lock(void);
void threads_unlock(void);
/* Starts a thread of the program; 1 when it cannot. */
int spawn(int sock, u64 pc, u64 sp, u64 a0, u64 a1, u64 record_number);
/* Makes the child of a fork, in which only the thread t runs, ready for the
 * channel sock and the lifeline life. */
void fork_child(struct helper_thread *t, int sock, int life);
/* Does a call of the runtime in the helper: 1 done, 2 done and the loader wants
 * the thread stopped, 0 not one of these. */
int local_call(struct helper_thread *t, reg_t *r);
#if defined(__x86_64__) || defined(__i386__)
/* mrun_set_tp: sets %gs of the thread. */
void set_tp(reg_t *r, void *uc);
#endif
/* For a SIGALRM in a function of mrun_direct whose call is done: makes uc the
 * state after its return. Returns 1 when the program can stop. */
int leave_direct(void *uc);
#if defined(__x86_64__)
/* Finishes the call of mrun_direct_call that the loader has; 1 if the signal is
 * that of one. */
int finish_direct(struct helper_thread *t, int sig, void *uc);
#endif

/* traps.c */
/* Returns to the program with the registers of the report, and starts a time
 * slice if one is due. */
void resume(struct helper_thread *t, void *uc);
/* Tells the loader that the program is interrupted (TrapKind), and does what it
 * answers. */
void interrupted(struct helper_thread *t, void *uc, void *info, u64 kind);
/* The handler of SIGSYS: a system call of the program. */
void on_sigsys(int sig, void *info, void *uc);
/* Whether the thread was interrupted in the code of the helper. */
int in_helper(void *uc);
/* Moves uc out of a stub of patch-aarch64 (arm64). */
void leave_stub(void *uc);
/* The handler of SIGALRM. */
void on_alarm(int sig, void *info, void *uc);

/* faults.c */
/* The handler of the faults of the program. */
void on_fault(int sig, void *info, void *uc);
/* The operations ADDR32 and PTRAUTH_OFF. */
void addr32_install(void);
void ptrauth_off(void);
#if defined(__aarch64__)
/* The handler of SIGILL: emulates or replaces the instruction. */
void on_undefined_insn(int sig, void *info, void *uc);
#endif

#pragma GCC visibility pop

#endif // OSXCROSS_MACHO_RUN_NATIVE_RUNNER_HELPER_H
