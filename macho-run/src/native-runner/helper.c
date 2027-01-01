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
 * A fault of the program (SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP) goes to the
 * loader, which may answer with the registers of a signal handler of the
 * program. A fault of the helper's own code ends the helper with the signal. On
 * aarch64 the handler of SIGILL first tries to execute the instruction itself
 * (emulate-aarch64.h) and then to replace it (patch-aarch64.h). The loader does
 * not see that, only a fault of an access to memory.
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
 * loader's request before it goes on (struct record).
 *
 * A context is what the register block does not hold: the segment registers,
 * the flags that a program cannot set (the block has the others) and the FP and
 * SIMD registers (slot 0: the state at the start of the program, for new
 * threads). The loader keeps the contexts of the threads that do not run; the
 * helper keeps one slot for each. The time slice is a one-shot timer (SIGALRM)
 * that the helper arms when a slice starts (see resume).
 */
#include "../macho-runtime/include/mrun-interface.h"
#include "direct-call.h"
#include "protocol.h"

/* helper.ld puts it behind the headers. */
__attribute__((section(".interface"),
               used)) static const struct mrun_interface interface_tag = {
    MACHO_RUN_INTERFACE_TAG, MACHO_RUN_INTERFACE};

#if defined(__arm__)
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
#elif defined(__aarch64__)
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
#elif defined(__x86_64__)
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
#elif defined(__i386__)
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

typedef unsigned int u32;
typedef unsigned long long u64;
typedef unsigned long uptr;

#define FD_SOCK 3
#define SIGSYS 31
#define SIGALRM 14
#define SIGSEGV 11

/* The system call n of Linux with its arguments; returns the result of the
 * kernel, a negative errno on failure. It is inside the image, so the seccomp
 * filter lets it through. */
#if defined(__arm__)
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
#elif defined(__aarch64__)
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
#elif defined(__i386__)
/* helper-i386.S */
extern long sc(long n, long a, long b, long c, long d, long e, long f);
#else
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
#endif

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
__attribute__((noreturn)) static void die(int code) {
  for (;;)
    sc(NR_exit_group, code, 0, 0, 0, 0, 0);
}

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
static char shared_table[SHARED_COUNT][SHARED_SIZE]
    __attribute__((aligned(65536)));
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
static char thread_memory[THREAD_SLOTS][THREAD_MEMORY]
    __attribute__((aligned(THREAD_MEMORY)));
#define SLOT(i) ((struct helper_thread *)thread_memory[i])
/* The state of the thread that runs a signal handler: the signal stack of a
 * thread is in its memory. */
#define CURRENT_THREAD()                                                       \
  ((struct helper_thread *)((uptr)__builtin_frame_address(0) &                 \
                            ~(uptr)(THREAD_MEMORY - 1)))

static int real_threads; /* real threads (REAL_THREADS) */
/* the C library, in which the program takes no signal */
static u64 lib_start, lib_size;
/* the mask of a word of the program: 0xffffffff for a 32-bit one */
static u64 word_mask;
/* real threads: the sequence number of the last operations applied */
static volatile u32 applied;
static u64 slice_us; /* the time slice, 0: no preemption */
/* the timer is to start again: the slice ended, or another thread or slice
 * length follows */
static int new_slice;
/* the helper takes the start state of the program (slot 0) */
static int capturing;
static int spawn_lock; /* for the search of a free slot in spawn */
/* the highest slot in use so far */
static struct helper_thread *last_slot = SLOT(0);
/* the lifeline for the next child (FORK_LIFE) */
static int fork_life = -1;
/* that of this process if it is such a child */
static int own_life = -1;
/* polls of the channel before the helper sleeps in recvmsg; 0 with one CPU */
static int spin_tries;
static void ctx_save(void *uc, u64 slot);
static void ctx_restore(void *uc, u64 slot);
static void timer_disarm(void);

struct iovec {
  void *base;
  uptr len;
};

struct msghdr {
  void *name;
  u32 namelen;
  struct iovec *iov;
  uptr iovlen;
  void *control;
  uptr controllen;
  int flags;
};

struct cmsghdr {
  uptr len;
  int level;
  int type;
};

/* Writes the n bytes at p to the channel of t; ends the helper if it cannot. */
static void send_all(struct helper_thread *t, const void *p, uptr n) {
  const char *c = p;

  while (n) {
    long r = sc(NR_write, t->sock, (long)c, n, 0, 0, 0);

    if (r <= 0)
      die(120);
    c += r;
    n -= r;
  }
}

static void ctx_jump_child(void *arg);

/* A new thread of the program: its state (registers, channel) is in T. */
static int spawn(int sock, u64 pc, u64 sp, u64 a0, u64 a1, u64 record_number) {
  struct helper_thread *c = 0;

  while (__atomic_exchange_n(&spawn_lock, 1, __ATOMIC_ACQUIRE))
    sc(NR_sched_yield, 0, 0, 0, 0, 0, 0);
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

  __atomic_store_n(&spawn_lock, 0, __ATOMIC_RELEASE);
  return r < 0;
}

static void addr32_install(void);
static void ptrauth_off(void);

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
static void fork_child(struct helper_thread *t, int sock, int life) {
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

/* One message of the loader: map, protect and unmap what it says; with run set,
 * take its registers. */
static int receive_message(struct helper_thread *t) {
  char *message = t->message;
  char *control = t->control;
  struct iovec iov = {message, sizeof t->message};
  struct msghdr mh = {0, 0, &iov, 1, control, sizeof t->control, 0};
  long n = -11; /* EAGAIN */

  /* The loader usually answers within a few microseconds. Waking a sleeping
   * process takes several times that. */
  for (int i = 0; i < spin_tries && n == -11; i++) {
    n = sc(NR_recvmsg, t->sock, (long)&mh, 0x40 /* MSG_DONTWAIT */, 0, 0, 0);
    /* the close of the socket may be reported before the last message, see
     * recvBlock in the loader */
    if (!n)
      n = -11;
  }
  if (n == -11)
    n = sc(NR_recvmsg, t->sock, (long)&mh, 0, 0, 0, 0);

  if (n < (long)(24 + sizeof t->report.regs))
    die(120);
  u64 nops = ((u64 *)message)[0], run = ((u64 *)message)[1],
      seq = ((u64 *)message)[2];

  if (nops > MAX_OPS)
    die(120);
  /* no descriptor left for one of the message */
  if (mh.flags & 8 /* MSG_CTRUNC */)
    die(117);
  const u64 *op = (const u64 *)(message + 24 + sizeof t->report.regs);
  const int *fd = 0;

  if (mh.controllen >= sizeof(struct cmsghdr))
    fd = (const int *)(control + (sizeof(struct cmsghdr) + sizeof(uptr) - 1) /
                                     sizeof(uptr) * sizeof(uptr));
  /* Real threads: operations of different threads are applied in the order of
   * their numbers. */
  if (seq) {
    u32 a;

    while ((a = __atomic_load_n(&applied, __ATOMIC_ACQUIRE)) != (u32)(seq - 1))
      sc(NR_futex, (long)&applied, 128, a, 0, 0, 0);
  }

  for (u64 i = 0; i < nops; i++, op += 4) {
    long r;

    if (op[0] == REAL_THREADS) {
      if (!fd)
        die(121);
      r = sc(NR_mmap, (long)shared_table, sizeof shared_table, 3,
             0x11 /* MAP_SHARED | MAP_FIXED */, *fd, 0);
      sc(NR_close, *fd++, 0, 0, 0, 0, 0);
      if (r < 0 && r > -4096)
        die(121);
      real_threads = 1;
      word_mask = (op[1] & 0xff) == 4 ? 0xffffffffull : ~0ull;
      lib_start = op[2];
      lib_size = op[3];
      t->record = (struct record *)shared_table[op[1] >> 8];
      t->record->head.tid = (u32)t->report.tid;
      continue;
    }

    if (op[0] == SPAWN) {
      if (!fd || i + 1 >= nops)
        die(121);
      int sock = *fd++;

      t->spawn_failed |= spawn(sock, op[1], op[2], op[5], op[6], op[7]);
      i++;
      op += 4;
      continue;
    }

    if (op[0] == FORK_LIFE) {
      if (!fd)
        die(121);
      fork_life = *fd++;
      continue;
    }

    if (op[0] == FORK) { /* the last operation of its message */
      if (!fd || fork_life < 0)
        die(121);
      int life = fork_life;

      fork_life = -1;
      /* with vfork the other threads run on, and the child gets their copy of
       * the text */
      patch_lock();
      r = sc(NR_clone, 17 /* SIGCHLD */, 0, 0, 0, 0, 0);
      if (r == 0) {
        fork_child(t, *fd, life);
        return 0;
      }

      patch_unlock();
      sc(NR_close, *fd++, 0, 0, 0, 0, 0);
      sc(NR_close, life, 0, 0, 0, 0, 0);
      t->report.kind = TRAP_FORKED;
      t->report.fault_signal = (u64)(long long)r;
      send_all(t, &t->report, sizeof t->report);
      continue;
    }

    if (op[0] == CONFIRM) {
      t->report.kind = TRAP_APPLIED;
      send_all(t, &t->report, sizeof t->report);
      continue;
    }

    if (op[0] == SET_GROUP) {
      if (op[1])
        sc(NR_setpgid, 0, op[1], 0, 0, 0, 0);
      else
        sc(NR_setsid, 0, 0, 0, 0, 0, 0);
      continue;
    }

    /* PR_SET_NAME: the process takes the name of the program */
    if (op[0] == SET_NAME) {
      sc(NR_prctl, 15, (long)&op[1], 0, 0, 0, 0);
      continue;
    }

    if (op[0] == ADDR32) {
      addr32_install();
      continue;
    }

    if (op[0] == PTRAUTH_OFF) {
      ptrauth_off();
      continue;
    }

#if defined(__aarch64__)
    if (op[0] == PATCH_TEXT) {
      patch_lock();
      patch_add_text(op[1], op[2], op[3] & ~0xfffull, (op[3] & 0xfff) << 16);
      patch_unlock();
      continue;
    }

    if (op[0] == INSN_COUNTS) {
      if (!fd)
        die(121);
      r = sc(NR_mmap, 0, sizeof *patch_counters, 3, 1 /* MAP_SHARED */, *fd, 0);
      sc(NR_close, *fd++, 0, 0, 0, 0, 0);
      if (r > 0 || r <= -4096)
        patch_counters = (struct patch_counters *)r;
      continue;
    }
#endif

    /* shmat with SHM_REMAP; SHM_RDONLY without PROT_WRITE, SHM_EXEC with
     * PROT_EXEC */
    if (op[0] == MAP_SHM) {
      long flags =
          040000 | (op[3] & 2 ? 0 : 010000) | (op[3] & 4 ? 0100000 : 0);

      patch_lock();
      patch_forget(op[1], op[2], 1);
      r = sc(NR_shmat, (long)(op[3] >> 8), op[1], flags, 0, 0, 0);
      patch_unlock();
      if (r < 0 && r > -4096)
        die(121);
      continue;
    }

    /* A second mapping of the pages from the one before the address on (an old
     * size of 0). The part from the address on moves there. */
    if (op[0] == FILE_AGAIN) {
      r = sc(NR_mremap, op[1] - 4096, 0, op[2] + 4096, 1 /* MREMAP_MAYMOVE */,
             0, 0);
      if (r > 0 || r <= -4096) {
        long q = r;

        r = sc(NR_mremap, q + 4096, op[2], op[2], 3 /* and MREMAP_FIXED */,
               op[1], 0);
        sc(NR_munmap, q, 4096, 0, 0, 0, 0);
      }
      if (r < 0 && r > -4096)
        die(121);
      continue;
    }

    if (op[0] >= CTX_SAVE) {
      if (!t->cur_uc || (op[0] < SET_SLICE && op[1] >= CONTEXT_SLOTS))
        die(121);
      if (op[0] == CTX_SAVE) {
        ctx_save(t->cur_uc, op[1]);
      } else if (op[0] == CTX_RESTORE) {
        ctx_restore(t->cur_uc, op[1]);
#if defined(__aarch64__)
        t->exclusive.size = 0;
#endif
        new_slice = 1;
      } else {
        slice_us = op[1];
        new_slice = 1;
        if (!slice_us)
          timer_disarm();
      }
      continue;
    }

    /* The instructions that are replaced must be those of the mapping that
     * patch_add_text() was told about. A page that is only made readable and
     * executable once more stays that. */
    patch_lock();
    if (op[0] != PROTECT || op[3] != 5)
      patch_forget(op[1], op[2], op[0] != PROTECT);

    /* MAP_SHARED or MAP_PRIVATE, with MAP_FIXED; the protection is in the low
     * byte of op[3], the file offset in pages above it */
    if (op[0] == MAP_SHARED_PAGES || op[0] == MAP_PRIVATE_PAGES) {
      long flags = (op[0] == MAP_SHARED_PAGES ? 0x01 : 0x02) | 0x10;

      if (!fd)
        die(121);
#if defined(__arm__) || defined(__i386__)
      /* mmap2: pages */
      r = sc(NR_mmap, op[1], op[2], op[3] & 0xff, flags, *fd,
             (long)(op[3] >> 8));
#else
      r = sc(NR_mmap, op[1], op[2], op[3] & 0xff, flags, *fd,
             (long)(op[3] >> 8) * 4096);
#endif
      sc(NR_close, *fd++, 0, 0, 0, 0, 0);
    } else if (op[0] == PROTECT) {
      r = sc(NR_mprotect, op[1], op[2], op[3], 0, 0, 0);
    } else {
      r = sc(NR_munmap, op[1], op[2], 0, 0, 0, 0);
    }
    patch_unlock();

    if (r < 0 && r > -4096)
      die(121);
  }

  if (seq) {
    __atomic_store_n(&applied, (u32)seq, __ATOMIC_RELEASE);
    sc(NR_futex, (long)&applied, 129, 0x7fffffff, 0, 0, 0);
  }

  if (run) {
    const reg_t *src = (const reg_t *)(message + 24);

    for (int i = 0; i < REGS; i++)
      t->report.regs[i] = src[i];
    if (t->spawn_failed)
      t->report.regs[S_RET] = (reg_t)-35; /* EAGAIN of Darwin */
    t->spawn_failed = 0;
  }

  return run != 0;
}

/* The context of the signal: the register block as the loader sees it. */
#if defined(__arm__)
/* uc_mcontext.arm_r0 ... arm_pc, arm_cpsr: 17 words */
#define UC_REGS(uc) ((reg_t *)((char *)(uc) + 32))
#define CTX_REGS 17
#define CTX_FLAGS 16
#define CTX_KEEP(i) 0
#define CTX_FP 304 /* the VFP record of uc_regspace, without its header */
#define TFLAG 0x20u
#define USER_FLAGS 0xf80f0000u /* N, Z, C, V, Q, GE */

/* The register block R from the signal context uc. */
static void from_uc(reg_t *R, void *uc) {
  reg_t *r = UC_REGS(uc);

  for (int i = 0; i < CTX_REGS; i++)
    R[i] = r[i];
  /* the Thumb bit travels in bit 0 of the pc, as in Unicorn */
  R[15] |= (r[16] >> 5) & 1;
}

/* The register block R into the signal context uc. */
static void to_uc(reg_t *R, void *uc) {
  reg_t *r = UC_REGS(uc);

  for (int i = 0; i < 15; i++)
    r[i] = R[i];
  r[15] = R[15] & ~1u;
  r[16] = (r[16] & ~(TFLAG | USER_FLAGS)) | ((R[15] & 1) << 5) |
          (R[16] & USER_FLAGS);
}

/* The record with the VFP and NEON registers in uc_regspace: its body, and the
 * size of that. */
static char *fp_area(void *uc, u32 *size) {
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
static reg_t start_flags(reg_t f) {
  return f & ~0xfe0ffc20u; /* N, Z, C, V, Q, GE, IT and T cleared */
}
#elif defined(__aarch64__)
/* x0-x30, sp, pc, pstate */
#define UC_REGS(uc) ((reg_t *)((char *)(uc) + 0xb8))
#define CTX_REGS 34
#define CTX_FLAGS 33
#define CTX_KEEP(i) 0
/* fpsr, fpcr and v0-v31 of the fpsimd_context, without its header */
#define CTX_FP 528

/* The register block R from the signal context uc. */
static void from_uc(reg_t *R, void *uc) {
  reg_t *r = UC_REGS(uc);

  for (int i = 0; i < REGS; i++)
    R[i] = r[i];
}

/* The register block R into the signal context uc. */
static void to_uc(reg_t *R, void *uc) {
  reg_t *r = UC_REGS(uc);

  for (int i = 0; i < CTX_FLAGS; i++)
    r[i] = R[i];
  /* N, Z, C, V */
  r[CTX_FLAGS] = (r[CTX_FLAGS] & ~0xf0000000ul) | (R[CTX_FLAGS] & 0xf0000000ul);
}

/* The record with the FP and SIMD registers in uc_mcontext.__reserved: its
 * body, and the size of that. */
static char *fp_area(void *uc, u32 *size) {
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
static reg_t start_flags(reg_t f) {
  return f & ~0xf0000000ul; /* N, Z, C, V cleared */
}
#elif defined(__x86_64__)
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
#else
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
#endif

#if defined(__x86_64__) || defined(__i386__)
#define USER_FLAGS 0xcd5 /* CF, PF, AF, ZF, SF, DF, OF */

/* The register block R from the signal context uc. */
static void from_uc(reg_t *R, void *uc) {
  const reg_t *g = UC_REGS(uc);

  for (int i = 0; i < REGS; i++)
    R[i] = g[(int)greg_of_slot[i]];
}

/* The register block R into the signal context uc. */
static void to_uc(reg_t *R, void *uc) {
  reg_t *g = UC_REGS(uc);
  reg_t flags =
      (g[CTX_FLAGS] & ~(reg_t)USER_FLAGS) | (R[REGS - 1] & USER_FLAGS);

  for (int i = 0; i < REGS; i++)
    g[(int)greg_of_slot[i]] = R[i];
  g[CTX_FLAGS] = flags;
}

/* The xsave area that uc_mcontext.fpregs points to (after the 23 gregs of
 * x86_64, the 19 of i386); its software bytes (at offset 464 of the fxsave
 * area) give the size. */
static char *fp_area(void *uc, u32 *size) {
  char *p =
      *(char **)((char *)UC_REGS(uc) + (sizeof(reg_t) == 8 ? 23 * 8 : 19 * 4));

  if (!p) {
    *size = 0;
    return 0;
  }

  char *fx = p + FP_LEGACY;

  *size = FP_LEGACY +
          (*(u32 *)(fx + 464) == 0x46505853u ? *(u32 *)(fx + 480) : 512);
  return p;
}

/* The flags of a thread at its start, from the flags f of the program. */
static reg_t start_flags(reg_t f) {
  (void)f;
  return 0x202; /* IF */
}
#endif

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
static void ctx_save(void *uc, u64 slot) {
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

static void ctx_restore(void *uc, u64 slot) {
  struct context *c = &contexts[slot];
  u32 size;
  char *fp = fp_area(uc, &size);

  copy(UC_REGS(uc), c->regs, sizeof c->regs);
  CURRENT_THREAD()->pstate_bits = c->pstate_bits;
  if (fp && size == c->fp_size)
    copy(fp, c->fp, size);
#if defined(__x86_64__)
  sc(NR_arch_prctl, 0x1001, (long)c->gsbase, 0, 0, 0, 0); /* ARCH_SET_GS */
#elif defined(SET_TP)
  SET_TP(c->tp);
#endif
}

/* The start state of the program (slot 0), for the threads that start later: no
 * general registers, no flags set, the FP state of a new process. */
static void ctx_start(void *uc) {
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
static void drop_alarm(void) {
  static const u64 alrm = 1ull << (SIGALRM - 1);
  static const uptr ts[2];

  sc(NR_sigtimedwait, (long)&alrm, 0, (long)ts, 8, 0, 0);
}

/* Stops the timer of the time slice. */
static void timer_disarm(void) {
  static const uptr zero[4];

  sc(NR_setitimer, 0, (long)zero, 0, 0, 0, 0);
  drop_alarm();
}

/* The loader's answer is in the registers of the signal context: continue the
 * program, and start a slice if one is due. A system call does not start one: a
 * thread that makes calls all the time would keep its turn for ever. A timer
 * that expires while the loader works stays pending and interrupts the program
 * at once. */
static void resume(struct helper_thread *t, void *uc) {
  to_uc(t->report.regs, uc);

  if (slice_us && new_slice) {
    uptr val[4] = {0, 0, (uptr)slice_us / 1000000, (uptr)slice_us % 1000000};

    drop_alarm();
    sc(NR_setitimer, 0, (long)val, 0, 0, 0, 0);
    new_slice = 0;
  }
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
extern char mrun_direct_begin[], mrun_direct_end[];
extern void mrun_direct_clock(void), mrun_direct_wake(void),
    mrun_direct_yield(void), mrun_direct_barrier(void), mrun_direct_call(void);
extern char mrun_direct_call_return[], mrun_direct_call_moved[];
_Static_assert(__builtin_offsetof(struct record, head.mask) == DIRECT_MASK,
               "mrun_direct_call");
_Static_assert(sizeof(struct record) <= DIRECT_LISTENING, "mrun_direct_call");
_Static_assert(DIRECT_ASK + sizeof(reg_t[REGS]) <= DIRECT_ANSWER,
               "mrun_direct_call");
_Static_assert(DIRECT_MOVED + sizeof(u32) <= SHARED_SIZE - 2 * sizeof(u32),
               "PROGRAM_PID is behind it");
#endif

/* Real threads: the calls of the runtime that the helper does itself. Returns 1
 * when REGS holds the result, 2 when the loader also wants the thread stopped,
 * 0 when the call is one for the loader. */
static int local_call(struct helper_thread *t, reg_t *r) {
  u64 num = r[S_NUM] & word_mask;

  /* mrun_fwait(address, value, microseconds or -1): 0 woken, 1 timeout, 2 value
   * differs. Not the private futex of the process: the kernel wakes the tid
   * word of a thread that ends with a shared one, and the guest memory is a
   * shared mapping. mrun_fwait_sig: the SIGALRM of the loader ends the
   * wait (on_alarm ignores it here), and the call goes to the loader, which
   * says whether the program has a signal to take (3) or the wait goes on (4).
   */
  if (num == CALL_THREAD_WAIT || num == CALL_THREAD_WAIT_SIGNAL) {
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
   * guest in the second argument register. */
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
  if (num == CALL_DIRECT) { /* mrun_direct(function), see mrun-interface.h */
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
    return 1;
  }
#endif

  /* mrun_texit(tid): the thread ends. The guest does not use its stack any more
   * (the handler runs on the signal stack), so the word *tid can be cleared and
   * its waiters woken now. */
  if (num == CALL_THREAD_EXIT) {
    u64 tid = r[S_A0] & word_mask;

    if (tid) {
      __atomic_store_n((volatile u32 *)tid, 0, __ATOMIC_RELEASE);
      sc(NR_futex, (long)tid, 1, 0x7fffffff, 0, 0, 0);
    }

    t->report.kind = TRAP_THREAD_EXIT;
    for (int i = 0; i < REGS; i++)
      t->report.regs[i] = r[i];
    send_all(t, &t->report, sizeof t->report);
    int sock = t->sock;

    /* first: another thread may fork now, and the child closes what it finds
     * here */
    t->sock = -1;
    sc(NR_close, sock, 0, 0, 0, 0, 0);
    for (;;)
      sc(NR_exit, 0, 0, 0, 0, 0, 0);
  }

  return 0;
}

#if defined(__i386__)
/* mrun_set_tp(base, slot): %gs of the thread points at BASE (Darwin's thread
 * data). Every slot of the runtime's thread table has a descriptor of its own
 * in the LDT, which all threads share: the selector in %gs is the thread's, so
 * it follows the thread when the green threads take turns. */
static void set_tp(reg_t *r, void *uc) {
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
static void set_tp(reg_t *r, void *uc) {
  /* ARCH_SET_GS */
  long k = sc(NR_arch_prctl, 0x1001, (long)r[S_A0], 0, 0, 0, 0);

  (void)uc;
  r[S_RET] = k == 0 && real_threads
                 ? (reg_t)(uptr)&CURRENT_THREAD()->record->head.mask
                 : (reg_t)k;
}
#endif

/* The program is interrupted in UC (by a system call or the end of the slice):
 * tell the loader, and wait for what it wants to be done. */
static void interrupted(struct helper_thread *t, void *uc, void *info,
                        u64 kind) {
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
static void on_sigsys(int sig, void *info, void *uc) {
  (void)sig;
#if defined(__aarch64__) || defined(__arm__)
  if (UC_REGS(uc)[S_NUMBER] == CALL_CACHE_FLUSH)
    flush_code(UC_REGS(uc)[0], UC_REGS(uc)[1]);
#endif
  interrupted(CURRENT_THREAD(), uc, info, TRAP_SYSCALL);
}

/* Whether the thread was interrupted in the code of the helper. */
static int in_helper(void *uc) {
  reg_t r[REGS];

  from_uc(r, uc);
  return (r[S_PC] & ~(reg_t)1) >= (uptr)__base &&
         (r[S_PC] & ~(reg_t)1) < (uptr)__end;
}

/* The registers of the program in UC are those of the instruction that a stub
 * stands for, or behind it. */
static void leave_stub(void *uc) {
#if defined(__aarch64__)
  reg_t *r = UC_REGS(uc);

  patch_leave((uint64_t *)r, (uint64_t *)&r[S_PC], (uint64_t *)&r[CTX_FLAGS],
              0);
#else
  (void)uc;
#endif
}

/* SIGALRM in a function of mrun_direct, 1 if the program can stop: the system
 * call is done, and the registers in UC become those after the return. Most
 * signals for a thread that makes one such call after another arrive there. */
static int leave_direct(void *uc) {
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

/* SIGALRM: the time slice has ended, or the loader interrupts the thread. */
static void on_alarm(int sig, void *info, void *uc) {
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

/* The access of a SIGSEGV or SIGBUS: 1 read, 2 write, 0 not known. x86_64: bit
 * 1 of the page fault error code (uc_mcontext.gregs[REG_ERR]); aarch64: WnR
 * (bit 6) of the ESR in the esr_context record (magic 0x45535201) of
 * uc_mcontext.__reserved. */
static u64 fault_access(int sig, void *uc) {
  if (sig != SIGSEGV && sig != 7) /* SIGBUS */
    return 0;
#if defined(__x86_64__)
  return UC_REGS(uc)[19] & 2 ? 2 : 1;
#elif defined(__aarch64__)
  for (char *p = (char *)uc + 0x1d0, *e = p + 4096; p + 16 <= e && *(u32 *)p;
       p += *(u32 *)(p + 4))
    if (*(u32 *)p == 0x45535201u)
      return *(u64 *)(p + 8) & 0x40 ? 2 : 1;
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

#if defined(__x86_64__)
/* The ud2 of mrun_direct_call: the loader has the call and answers it through
 * the socket. The answer has all registers. Nothing is sent here, so the call
 * cannot run twice. */
static int finish_direct(struct helper_thread *t, int sig, void *uc) {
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

/* A fault: SIGSEGV, SIGBUS, SIGILL, SIGFPE or SIGTRAP. One of the program goes
 * to the loader. */
static void on_fault(int sig, void *info, void *uc) {
  struct helper_thread *t = CURRENT_THREAD();

#if defined(__x86_64__)
  if (finish_direct(t, sig, uc))
    return;
#endif

#if defined(__aarch64__)
  uptr pc = UC_REGS(uc)[S_PC];

  /* on_undefined_insn reports it */
  if (pc >= (uptr)access_begin && pc < (uptr)access_end) {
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

static void addr32_install(void) {
  struct ksigaction action = {(uptr)on_segv,
                              4 | 0x08000000 | 0x04000000,
                              (uptr)mrun_restorer,
                              {1ul << (SIGALRM - 1)}};

  if (sc(NR_sigaction, SIGSEGV, (long)&action, 0, 8, 0, 0))
    die(124);
}

/* SIGILL of the program: an instruction that this CPU lacks, or one that no CPU
 * has. */
static void on_undefined_insn(int sig, void *info, void *uc) {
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

static void ptrauth_off(void) {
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
static void addr32_install(void) {}

static void ptrauth_off(void) {}
#endif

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
/* see spinTries in loader/cpu/native/native.cpp */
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
