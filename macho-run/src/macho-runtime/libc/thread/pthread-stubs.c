/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* Threads and the pthread functions of the C library.

   A guest thread is a green thread (the loader switches between them on one CPU, see src/loader/core/scheduler.h)
   or, with --native, a thread of the host. Both run this code, so it uses atomic operations, and the loader
   offers the same two calls for waiting: mrun_fwait(address, value, microseconds) sleeps while the word at
   address still has the value (a futex), mrun_fwake(address, n) wakes waiters of an address. Nothing here
   assumes that no other thread runs between two instructions.

   The types are those of Darwin: a mutex, condition, once control and rwlock start with a word with a signature,
   the rest is ours. pthread_t is a pointer to the struct thr of the thread, as in Darwin, where the first two words
   of the thread (the signature and the list of cleanup handlers) are what pthread_cleanup_push and pop use. The
   thread number (1 is the main thread) is thr.id. */
#include <mrun-direct.h>
#include <mrun-fork.h>
#include <mrun-interface.h>
#include <errno.h>
#include <stdlib.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#define MAXT 4096 /* threads at a time, the main thread included */
/* The keys of Darwin: 0 to 255 are fixed slots of the system libraries (Go keeps a value in slot 6 without asking),
   pthread_key_create hands out the ones after them. 256 and 257 are taken when main starts, as on macOS. */
#define FIRSTKEY 256
#define MAXKEYS 768
#define DEF_STACK (512 << 10) /* the default of Darwin */
#if defined(__arm__) || defined(__arm64__) /* PTHREAD_STACK_MIN of <limits.h>, which -ffreestanding hides */
#define STACK_MIN 16384
#else
#define STACK_MIN 8192
#endif
#define NOTIMEOUT ((unsigned long)-1)
#define FOREVER (~0ull)             /* a wait in nanoseconds without a limit */
#define MAX_SECONDS 10000000000ll   /* longer times are cut to this (317 years), so that they fit in nanoseconds */
#define ACQ __ATOMIC_ACQUIRE
#define REL __ATOMIC_RELEASE
#define SEQ __ATOMIC_SEQ_CST

typedef int wait_fn(volatile void* addr, unsigned val, unsigned long us);

/* System calls of the loader (sys.S, sys-arm64.S). */
extern int mrun_tnew(unsigned long* block); /* start a thread: entry, fn, arg, stack base, stack size, number */
extern void* mmap(void*, size_t, int, int, int, long long);
extern void* mrun_map_low(void*, size_t, int, int, int, long long); /* below 4 GB, see owner[] */
extern int munmap(void*, size_t);
/* Wait while *addr == val: 0 woken, 1 timeout, 2 the word differs (no wait). us = -1: no timeout. */
extern int mrun_fwait_raw(volatile void* addr, unsigned val, unsigned long us);
extern int mrun_fwake_raw(volatile void* addr, long n);
extern unsigned long mrun_wait_us(uint64_t ns);

/* The number of threads in a wait call, by the hash of the address. The wake call is a system call (also a trap into the
   loader or a signal in the helper without mrun_direct), and most wake calls find nobody waiting: a condition variable, a
   rwlock and the os_sync and __ulock functions that libc++ uses do not know whether they have waiters. Two addresses
   with the same hash cost no more than a wake call for nobody.

   A waiter counts itself before the kernel or the loader looks at the word, and a waker looks at the count after it
   changed the word. A full barrier stands between the two steps on both sides, so a waker that reads 0 ran before the
   waiter counted itself, and the waiter then sees the new word and does not sleep. */
#define WAIT_BUCKETS 256
static struct {
  _Alignas(64) volatile int n;
} waiters[WAIT_BUCKETS];
static volatile unsigned waiters_forks; /* counted by the child of fork, which has none of the waiters */

static volatile int* waiters_of(volatile void* addr) {
  return &waiters[((uint32_t)((uintptr_t)addr >> 2) * 0x9e3779b1u) >> 24].n; /* WAIT_BUCKETS */
}

static inline __attribute__((always_inline)) int counted_wait(wait_fn* wait, volatile void* addr, unsigned val, unsigned long us) {
  volatile int* n = waiters_of(addr);
  unsigned forks = waiters_forks;
  int r;

  __atomic_add_fetch(n, 1, SEQ);
  __atomic_thread_fence(SEQ);
  r = wait(addr, val, us);
  /* A signal handler that ran in the wait may have called fork: then this is the child, which has cleared the counts. */
  if (forks == waiters_forks)
    __atomic_sub_fetch(n, 1, SEQ);
  return r;
}

int mrun_fwait(volatile void* addr, unsigned val, unsigned long us) {
  return counted_wait(mrun_fwait_raw, addr, val, us);
}

/* As mrun_fwait; 3: a signal ended the wait (its handler has run). For the waits that Darwin interrupts. With --native
   and real threads, 4: a signal that was not for this thread ended the wait, which goes on for the time left. */
extern int mrun_fwait_sig_raw(volatile void* addr, unsigned val, unsigned long us);
extern int mrun_clock_ns(int id, uint64_t* ns);

int mrun_fwait_sig(volatile void* addr, unsigned val, unsigned long us) {
  uint64_t t0 = 0, t1;
  int timed = us != NOTIMEOUT && mrun_clock_ns(6, &t0) == 0;

  for (;;) {
    unsigned long left = us;

    if (timed && mrun_clock_ns(6, &t1) == 0) {
      uint64_t used = (t1 - t0) / 1000;

      left = used >= us ? 0 : us - (unsigned long)used;
    }

    int r = counted_wait(mrun_fwait_sig_raw, addr, val, left);

    if (r != 4)
      return r;
  }
}

int mrun_fwake(volatile void* addr, long n) { /* wake n (-1: all) waiters of addr; returns how many */
  __atomic_thread_fence(SEQ);
  if (!__atomic_load_n(waiters_of(addr), SEQ))
    return 0;
#ifdef __x86_64__
  if (mrun_direct_wake) {
    long k = mrun_direct_wake(addr, n < 0 || n > 0x7fffffff ? 0x7fffffff : n);

    return k < 0 ? 0 : (int)k; /* a bad address wakes nobody */
  }
#endif
  return mrun_fwake_raw(addr, n);
}

/* SHARED: the waiters can be in other processes, which the counts do not have. */
static int fwake(volatile void* addr, long n, int shared) {
  return shared ? mrun_fwake_raw(addr, n) : mrun_fwake(addr, n);
}

/* WAIT for NS nanoseconds, FOREVER for no limit. The microseconds of a 32-bit program hold no more than 71 minutes, so
   a long wait is made in pieces. Returns 1 (timeout) only when the whole time has passed. */
static int wait_long(wait_fn* wait, volatile void* addr, unsigned val, unsigned long long ns) {
  if (ns == FOREVER)
    return wait(addr, val, NOTIMEOUT);

  uint64_t t0 = 0, now;
  unsigned long long left = ns;
  int clock = mrun_clock_ns(6, &t0) == 0;

  for (;;) {
    unsigned long us = mrun_wait_us(left);
    int r = wait(addr, val, us);

    if (r != 1 || left <= us * 1000ull)
      return r;
    if (clock && mrun_clock_ns(6, &now) == 0) {
      if (now - t0 >= ns)
        return 1;
      left = ns - (now - t0);
    } else { /* --fixed-clock */
      left -= us * 1000ull;
    }
  }
}

/* wait_long for the other parts of the library. SIGNALS: a signal ends the wait (returns 3). */
int mrun_fwait_ns(volatile void* addr, unsigned val, unsigned long long ns, int signals) {
  return wait_long(signals ? mrun_fwait_sig : mrun_fwait, addr, val, ns);
}
extern void mrun_tyield(void);
/* The thread ends. The loader (or the kernel, for a host thread) sets *tid to 0 and wakes its waiters when
   the thread no longer uses its stack. */
extern void mrun_texit(volatile int* tid) __attribute__((noreturn));
/* Set by mach/mach-ipc.c when a thread first waits there: a static program without Mach ports does not need that file. */
void (*volatile mrun_mach_thread_exit)(void);

/* --- locks --- */

static inline __attribute__((always_inline)) void lock(volatile int* l, wait_fn* wait) {
  int c = 0;

  if (__atomic_compare_exchange_n(l, &c, 1, 0, ACQ, __ATOMIC_RELAXED))
    return;
  for (int i = 0; i < 40; i++) { /* short critical sections: a spin is cheaper than a wait */
    c = 0;
    if (!*l && __atomic_compare_exchange_n(l, &c, 1, 0, ACQ, __ATOMIC_RELAXED))
      return;
  }

  c = __atomic_exchange_n(l, 2, ACQ);
  while (c) {
    wait(l, 2, NOTIMEOUT);
    c = __atomic_exchange_n(l, 2, ACQ);
  }
}

/* A lock of the C library. No handler runs during the wait: it could find another lock of the library held. */
void mrun_lock(volatile int* l) {
  lock(l, mrun_fwait);
}

/* A lock of the program. A signal interrupts the wait: its handler runs, or it ends the program, and the wait goes on. */
void mrun_lock_user(volatile int* l) {
  lock(l, mrun_fwait_sig);
}

/* Green threads: the woken waiter runs only when this thread gives up the CPU. A loop that locks and unlocks would
   otherwise always have the lock again before the waiter runs. Real threads run at the same time and need no yield; only
   those with mrun_direct are known here. */
static void yield_to_woken(void) {
#ifdef __x86_64__
  if (mrun_direct_yield)
    return;
#endif
  mrun_tyield();
}

void mrun_unlock(volatile int* l) {
  if (__atomic_exchange_n(l, 0, REL) == 2) {
    mrun_fwake(l, 1);
    yield_to_woken();
  }
}

#define SIG_THREAD 0x54485244
struct cleanup {
  void (*routine)(void*);
  void* arg;
  struct cleanup* next;
};

struct thr {
  long sig;            /* the first two members are the layout that pthread_cleanup_push expects */
  struct cleanup* cleanup;
  int id;
  int worker;       /* made by mrun_worker_create */
  volatile int cancel_pending;
  int cancel_off;       /* pthread_setcancelstate: PTHREAD_CANCEL_DISABLE */
  int cancel_async;     /* pthread_setcanceltype: stored, a cancel takes place at a cancellation point anyway */
  volatile unsigned long cwait; /* the word of the wait that pthread_cancel wakes, 0 when not in such a wait */
  char name[64];
  int state;         /* 0 free, 1 in use (running, or finished and not yet joined or detached) */
  int detached;
  volatile int tid;  /* not 0 while the thread runs; mrun_texit sets it to 0 when the stack is free */
  void* result;
  int err;             /* errno of the thread */
  void* sjlj;          /* head of the chain of SJLJ frames (see mrun_sjlj_slot) */
  int policy, priority; /* pthread_setschedparam: stored, the loader does not use them */
  unsigned starts;      /* threads that had this slot before the current one, see mrun_thread_starts */
  int qos, qos_priority; /* requested QoS class, 0 for none, QOS_OPTED_OUT: kept, the loader does not use it */
  /* The stack of the thread (the main thread has the stack of the loader). The runtime allocates it, aligned to 64 KB,
     and keeps it for the next thread of this slot of the same size. */
  void* stack;
  unsigned long stack_size;
#ifdef __x86_64__
  void* const* tlv;         /* %gs:-24: see mrun_tls_get in tls/tlv.c */
  struct heap_cache* cache; /* %gs:-16: see cache_try in libc/malloc/malloc.c */
  /* With mrun_mask_shared, the signal mask of the thread, which the loader keeps up to date. Directly before tsd: setjmp
     and longjmp read it at %gs:-8. */
  const volatile unsigned* mask;
#endif
  /* The slots of Darwin's thread-specific data: 0 the pthread_t, 1 the address of errno (tsd_init), from FIRSTKEY on
     the values of pthread_getspecific. Programs read them inline, through %gs or TPIDRRO_EL0. */
#ifdef __arm64__
  __attribute__((aligned(4096))) /* see tp_thread */
#endif
  void* tsd[MAXKEYS];
};
/* The slots are allocated when a thread first uses them (thr_slot), 4096 of them would be 2 MB. */
static struct thr main_thr = {.sig = SIG_THREAD, .id = 1, .state = 1, .tid = 1, .policy = 1, .priority = 31};
static struct thr* T[MAXT + 1] = {[1] = &main_thr};
static int tmax = 1; /* the highest slot that has a struct */
volatile unsigned mrun_threads; /* started by pthread_create and not ended */
/* The threads that have not ended, the main thread and the workers included. When the last one ends, the program calls
   exit(0), once: a handler of that call can start threads, and their end must not end the program in its middle.
   The manager thread of libdispatch does not count while it is idle, see mrun_manager_idle. */
static volatile int live = 1;
static volatile int last_ended;
static int manager_idle; /* under the lock of kevent-local.c */

/* The stacks of the threads by granule: owner[address >> GSHIFT] is the number of the thread whose stack contains the
   address, 0 for the rest. 64-bit programs take the stacks from the mmap area (up to 256 GB, the granule is 512 KB). The
   other programs have 4 GB and take them below 4 GB (mrun_map_low: the loader allocates them from 0x20000000 to
   0x60000000, shared with the heap: about 900 stacks of 1 MB, or 1800 of 512 KB). */
#ifdef __LP64__
#define GSHIFT 19
#define NOWNER (1 << 19)
#else
#define GSHIFT 16
#define NOWNER 65536
#endif
#define GRAIN (1UL << GSHIFT)
static volatile unsigned short owner[NOWNER];
static volatile int tlock;          /* state, detached, the choice of a free slot; the keys and their destructors */
MRUN_FORK_LOCK(tlock, MRUN_RANK_THREADS);

/* A register that leads to the thread, for code that runs on a stack of the program (sigaltstack, makecontext).
   x86: %gs, the address of TSD. 64-bit ARM: TPIDR_EL0 with the same address. Darwin has it in TPIDRRO_EL0, which only
   the kernel can write, so the loader turns the reads of that register in the code of the program into reads of
   TPIDR_EL0 (src/loader/macho/thread-register.cpp). Code of Apple takes the low bits of TPIDR_EL0 for the number of the
   CPU, so they stay 0. 32-bit ARM: the thread register that user code can write, with the number of the thread. */
#if defined(__i386__) || defined(__x86_64__) || defined(__arm64__)
static int tp_set; /* tsd_init succeeded for the main thread */

static unsigned long tp_thread(void) {
  struct thr* th = NULL;

  if (tp_set)
#ifdef __i386__
    __asm__("movl %%gs:0, %0" : "=r"(th));
#elif defined(__x86_64__)
    __asm__("movq %%gs:0, %0" : "=r"(th));
#else
  {
    uint64_t v;

    __asm__ volatile("mrs %0, TPIDR_EL0" : "=r"(v));
    if (v)
      th = *(struct thr**)(unsigned long)v;
  }
#endif
  return th ? (unsigned long)th->id : 1;
}
#else
#define TP_SHIFT 12
__attribute__((target("arm"), noinline)) /* Thumb-1 has no access to it */
static unsigned long tp_thread(void) {
  unsigned long v;

  __asm__ volatile("mrc p15, 0, %0, c13, c0, 2" : "=r"(v));
  v >>= TP_SHIFT;
  return v > 1 && v <= MAXT && T[v] ? v : 1; /* 0 in the main thread */
}

__attribute__((target("arm"), noinline))
static void tp_init(struct thr* th) {
  unsigned long v = (unsigned long)th->id << TP_SHIFT;

  __asm__ volatile("mcr p15, 0, %0, c13, c0, 2" : : "r"(v));
}
#endif

/* The number of the thread that runs this code (1: the main thread). The thread is the one whose stack contains the
   stack pointer; this works before the register is set. Another address belongs to the main thread or to a stack of the
   program, and the register tells. */
unsigned long mrun_tself(void) {
  unsigned long g = (unsigned long)__builtin_frame_address(0) >> GSHIFT;
  unsigned id = g < NOWNER ? owner[g] : 0;

  return id ? id : tp_thread();
}
#define CUR T[mrun_tself()]

/* The owner of a lock. LOW is the thread number, for a lock that processes share with the low 19 bits of the process id
   above it. HIGH is then the rest of the process id with the thread number. Only the owner writes them, and another
   thread can read one from before a change and one from after it. Both contain the thread number, so that it takes itself
   for the owner only if a thread with its number in a process with an id that differs by a multiple of 2^19 had the lock
   as well. */
struct holder {
  volatile unsigned low, high;
};
static volatile int own_pid; /* 0: not known yet */

static struct holder self_owner(int shared) {
  struct holder o = {(unsigned)mrun_tself(), 0};

  if (shared) {
    unsigned pid = (unsigned)own_pid;

    if (!pid)
      own_pid = (int)(pid = (unsigned)getpid());
    o.high = o.low | pid >> 19 << 13;
    o.low |= pid << 13;
  }
  return o;
}

static inline int is_owner(const struct holder* o, const struct holder* me) {
  return o->low == me->low && o->high == me->high;
}

static inline void set_owner(struct holder* o, const struct holder* me) {
  o->high = me->high;
  o->low = me->low;
}

static int owned(const struct holder* o, int shared) {
  struct holder me = self_owner(shared);

  return is_owner(o, &me);
}

/* Without tlock: the caller may have suspended the thread that holds it. The structs are never freed. */
int mrun_thread_runs(unsigned id) {
  struct thr* th = id >= 1 && id <= MAXT ? __atomic_load_n(&T[id], ACQ) : NULL;

  return th && __atomic_load_n(&th->state, ACQ) == 1 && th->tid;
}

/* Distinguishes the threads that had number ID one after the other. ID must be one for which mrun_thread_runs is true. */
unsigned mrun_thread_starts(unsigned id) {
  return __atomic_load_n(&T[id], ACQ)->starts;
}

/* The numbers of the threads that run (the port that mach_thread_self returns), for task_threads. */
unsigned mrun_thread_ids(unsigned* out, unsigned max) {
  unsigned n = 0, last = (unsigned)__atomic_load_n(&tmax, ACQ);

  for (unsigned i = 1; i <= last && n < max; i++)
    if (mrun_thread_runs(i))
      out[n++] = i;
  return n;
}

int* mrun_errno_ptr(void) {
  return &CUR->err;
}

/* The chain of registered SJLJ frames of the current thread. Apple keeps it in a pthread key
   (__PTK_LIBC_DYLD_Unwind_SjLj_Key); fake/System/pthread_machdep.h maps the access to this address. */
void** mrun_sjlj_slot(void) {
  return &CUR->sjlj;
}

/* The thread-local blocks of the thread, and what _tlv_atexit has registered for it
   (macho-runtime/tls/tlv.c has the real ones). */
__attribute__((weak)) void mrun_tls_free(void) {}
__attribute__((weak)) void mrun_tlv_run_dtors(void) {}
/* Drop what other parts of the library keep by thread number for an ended thread with the number ID, before a new
   thread takes it or in a child of fork: thread-local blocks, the message of dlerror and the data of libdispatch. */
__attribute__((weak)) void mrun_tls_forget(int id) { (void)id; }
__attribute__((weak)) void mrun_dyld_forget(int id) { (void)id; }
__attribute__((weak)) void mrun_dispatch_forget(int id) { (void)id; }
__attribute__((weak)) void mrun_workqueue_forget(int id) { (void)id; }

static void forget_thread(int id) {
  mrun_tls_forget(id);
  mrun_dyld_forget(id);
  mrun_dispatch_forget(id);
  mrun_workqueue_forget(id);
}

/* --- keys --- */
/* The first key is reserved for the functions of _tlv_atexit. dyld does the same: it creates a key at process start and
   runs the list as its destructor, so the list runs in the first round, before the keys that the program (or
   emutls) creates later. _tlv_atexit sets the value of that key for the current thread. */
#define TLV_KEY FIRSTKEY
static void tlv_key_dtor(void* v) {
  (void)v;
  mrun_tlv_run_dtors();
}
static int key_used[MAXKEYS] = {[40 ... TLV_KEY + 1] = 1}; /* macOS lets a program set the fixed slots from 40 on */
static void (*key_dtor[MAXKEYS])(void*) = {[TLV_KEY] = tlv_key_dtor};
typedef unsigned long key_t_;

int pthread_key_create(key_t_* key, void (*dtor)(void*)) {
  int i;

  mrun_lock(&tlock);
  for (i = TLV_KEY + 2; i < MAXKEYS; i++)
    if (!key_used[i]) {
      key_dtor[i] = dtor;

      for (int t = 1; t <= tmax; t++)
        T[t]->tsd[i] = NULL;
      __atomic_store_n(&key_used[i], 1, REL);
      mrun_unlock(&tlock);
      *key = i;
      return 0;
    }
  mrun_unlock(&tlock);
  return EAGAIN;
}

/* A slot below the keys of the program, for the C library itself: the first key of a program is 258, as on macOS. */
int mrun_private_key_create(key_t_* key, void (*dtor)(void*)) {
  static int next = FIRSTKEY;
  int i = __atomic_sub_fetch(&next, 1, REL);

  key_dtor[i] = dtor;
  *key = (key_t_)i;
  return 0;
}

int pthread_key_delete(key_t_ key) {
  if (key <= TLV_KEY + 1 || key >= MAXKEYS || !key_used[key])
    return EINVAL;
  key_used[key] = 0;
  return 0;
}

int pthread_setspecific(key_t_ key, const void* v) {
  if (key >= MAXKEYS || !key_used[key])
    return EINVAL;
  CUR->tsd[key] = (void*)v;
  return 0;
}

void* pthread_getspecific(key_t_ key) {
  return key < MAXKEYS && (key_used[key] || key < FIRSTKEY) ? CUR->tsd[key] : NULL;
}

/* --- threads --- */
/* pthread_attr_t is the signature and 36 (32-bit) or 56 bytes. */
struct attr {
  long sig;
  size_t stack;
  size_t guard;
  int detach;
  int inherit, policy, priority;
  int qos, qos_priority; /* 0: none requested, QOS_OPTED_OUT, QOS_FIXED_SCHED */
  char* stack_top;       /* the high end, as on Darwin; 0: none */
};

#define SIG_ATTR 0x54544152
#define QOS_OPTED_OUT (-1)   /* set to QOS_CLASS_UNSPECIFIED or given scheduling parameters */
#define QOS_FIXED_SCHED (-2) /* attributes with scheduling parameters: they take no class any more */

int pthread_attr_init(void* a) {
  struct attr* p = a;
  p->sig = SIG_ATTR;
  p->stack = DEF_STACK;
  p->guard = 4096;
  p->detach = 0;
  p->inherit = 1; /* PTHREAD_INHERIT_SCHED */
  p->policy = 1;  /* SCHED_OTHER */
  p->priority = 31;
  p->qos = p->qos_priority = 0;
  p->stack_top = 0;
  return 0;
}

#define ATTR(a) ((struct attr*)(a))
#define CATTR(a) ((const struct attr*)(a))
#define ATTR_OK(a) ((a) && ATTR(a)->sig == SIG_ATTR)

int pthread_attr_destroy(void* a) {
  if (!ATTR_OK(a))
    return EINVAL;
  ATTR(a)->sig = 0;
  return 0;
}

int pthread_attr_getstacksize(const void* a, size_t* s) {
  if (!ATTR_OK(a))
    return EINVAL;
  *s = CATTR(a)->stack;
  return 0;
}

int pthread_attr_setstacksize(void* a, size_t s) {
  if (!ATTR_OK(a) || s < STACK_MIN || (s & 4095))
    return EINVAL;
  ATTR(a)->stack = s;
  return 0;
}

/* The runtime allocates the stack of a thread itself (mrun_tself finds the thread by it), so only the size of a stack
   that the program passes is used; its address is kept for the getters. */
int pthread_attr_setstack(void* a, void* addr, size_t s) {
  int r = pthread_attr_setstacksize(a, s);

  if (!r)
    ATTR(a)->stack_top = addr ? (char*)addr + s : 0;
  return r;
}

int pthread_attr_getstack(const void* a, void** addr, size_t* s) {
  if (!ATTR_OK(a))
    return EINVAL;
  *addr = CATTR(a)->stack_top ? CATTR(a)->stack_top - CATTR(a)->stack : NULL;
  *s = CATTR(a)->stack;
  return 0;
}

int pthread_attr_setstackaddr(void* a, void* top) {
  if (!ATTR_OK(a) || ((size_t)top & 4095))
    return EINVAL;
  ATTR(a)->stack_top = top;
  return 0;
}

int pthread_attr_getstackaddr(const void* a, void** top) {
  if (!ATTR_OK(a))
    return EINVAL;
  *top = CATTR(a)->stack_top;
  return 0;
}

int pthread_attr_getdetachstate(const void* a, int* d) {
  if (!ATTR_OK(a))
    return EINVAL;
  *d = CATTR(a)->detach ? 2 : 1;
  return 0;
}

int pthread_attr_setdetachstate(void* a, int d) {
  if (!ATTR_OK(a) || (d != 1 && d != 2))
    return EINVAL;
  ATTR(a)->detach = d == 2;
  return 0;
}

int pthread_attr_getguardsize(const void* a, size_t* s) {
  if (!ATTR_OK(a))
    return EINVAL;
  *s = CATTR(a)->guard;
  return 0;
}

int pthread_attr_setguardsize(void* a, size_t s) {
  if (!ATTR_OK(a))
    return EINVAL;
  ATTR(a)->guard = s;
  return 0;
}

int pthread_attr_getinheritsched(const void* a, int* v) {
  if (!ATTR_OK(a))
    return EINVAL;
  *v = CATTR(a)->inherit;
  return 0;
}

int pthread_attr_setinheritsched(void* a, int v) {
  if (!ATTR_OK(a) || (v != 1 && v != 2))
    return EINVAL;
  ATTR(a)->inherit = v;
  return 0;
}

int pthread_attr_getschedpolicy(const void* a, int* v) {
  if (!ATTR_OK(a))
    return EINVAL;
  *v = CATTR(a)->policy;
  return 0;
}

/* SCHED_OTHER 1, SCHED_RR 2, SCHED_FIFO 4 */
#define POLICY_OK(v) ((v) == 1 || (v) == 2 || (v) == 4)

int pthread_attr_setschedpolicy(void* a, int v) {
  if (!ATTR_OK(a) || !POLICY_OK(v))
    return EINVAL;
  ATTR(a)->policy = v;
  return 0;
}

int pthread_attr_getschedparam(const void* a, int* param) {
  if (!ATTR_OK(a))
    return EINVAL;
  *param = CATTR(a)->priority;
  return 0;
}

int pthread_attr_setschedparam(void* a, const int* param) {
  if (!ATTR_OK(a))
    return EINVAL;
  ATTR(a)->priority = *param;
  ATTR(a)->qos = QOS_FIXED_SCHED;
  ATTR(a)->qos_priority = 0;
  return 0;
}

int pthread_attr_getscope(const void* a, int* v) {
  if (!ATTR_OK(a))
    return EINVAL;
  *v = 1; /* PTHREAD_SCOPE_SYSTEM */
  return 0;
}

int pthread_attr_setscope(void* a, int s) {
  if (!ATTR_OK(a) || s != 1)
    return s == 2 ? ENOTSUP : EINVAL; /* PTHREAD_SCOPE_PROCESS */
  return 0;
}

#if defined(__i386__) || defined(__x86_64__) || defined(__arm64__)
#ifdef __x86_64__
static void* const tlv_none[257];

/* Gives __tlv_bootstrap the blocks with the thread-local variables of this thread, by image. It finds that of image I at
   (I + 1) * 8, so that a key is never 0. BLOCKS NULL: the thread has none. Returns 0 if %gs does not lead to the
   thread. */
int mrun_tlv_table(void* const* blocks) {
  if (!tp_set)
    return 0;
  CUR->tlv = blocks ? blocks - 1 : tlv_none;
  return 1;
}

extern int mrun_heap_own(void); /* libc/malloc/malloc.c */
extern struct heap_cache* mrun_heap_cache(int id);
#endif

/* Darwin's code finds the data of the current thread at %gs or TPIDRRO_EL0 (libpthread's tsd_private.h: slot 0
   _PTHREAD_TSD_SLOT_PTHREAD_SELF, slot 1 _PTHREAD_TSD_SLOT_ERRNO). On x86 the loader points the %gs of the calling
   thread at TSD (on i386 natively a descriptor per slot of T, so a thread keeps its own when the threads take turns on one host
   thread). AddressSanitizer takes %gs:0 as the start of the thread's TLS and clears the shadow of 4 KB from there. */
static int tsd_init(struct thr* th) {
#ifdef __x86_64__
  th->tlv = tlv_none;
  th->cache = mrun_heap_cache(th->id);
#endif
  th->tsd[0] = th;
  th->tsd[1] = &th->err;
#ifdef __arm64__
  __asm__ volatile("msr TPIDR_EL0, %0" : : "r"((uint64_t)(unsigned long)th->tsd));
  return 1;
#else
  extern long mrun_set_tp(void* base, unsigned long slot);
  long r = mrun_set_tp(th->tsd, th->id);

#ifdef __x86_64__
  _Static_assert(__builtin_offsetof(struct thr, mask) + 8 == __builtin_offsetof(struct thr, tsd), "setjmp needs this");
  _Static_assert(__builtin_offsetof(struct thr, cache) + 16 == __builtin_offsetof(struct thr, tsd), "cache_try needs this");
  _Static_assert(__builtin_offsetof(struct thr, tlv) + 24 == __builtin_offsetof(struct thr, tsd), "__tlv_bootstrap needs this");
  if (r > 0) {
    th->mask = (const volatile unsigned*)r;
    return 1;
  }
#endif
  return r == 0;
#endif
}

#ifdef __x86_64__
int mrun_mask_shared; /* native with real threads: struct thr has the address of the mask in each thread */

/* Startup, after mrun_tsd_main and mrun_direct_init: gives the threads heap caches of their own if fork can take them
   (mrun_heap_own). */
void mrun_heap_main(void) {
  if (tp_set && mrun_heap_own())
    main_thr.cache = mrun_heap_cache(main_thr.id);
}
#endif

void mrun_tsd_main(void) {
  tp_set = tsd_init(&main_thr);
#ifdef __x86_64__
  mrun_mask_shared = main_thr.mask != 0;
#endif
}
#endif

/* pthread_introspection_hook_install: create and destroy on the parent (destroy on the thread itself for a detached
   one), start and terminate on the thread, as Apple's libpthread delivers them. addr and size are the stack. For a
   worker of libdispatch, create comes on the thread itself (measured on macOS 27.3). ThreadSanitizer knows by this that
   it has not seen a pthread_create, and gives the thread its state. */
static void (*volatile introspection_hook)(unsigned, unsigned long, void*, size_t);

static void introspect(unsigned event, struct thr* th) {
  void (*h)(unsigned, unsigned long, void*, size_t) = __atomic_load_n(&introspection_hook, ACQ);

  if (h)
    h(event, (unsigned long)th, th->stack, th->stack_size);
}

void* pthread_introspection_hook_install(void* hook) {
  return (void*)__atomic_exchange_n(&introspection_hook, (void (*)(unsigned, unsigned long, void*, size_t))hook, SEQ);
}

static void thread_main(void* (*fn)(void*), void* arg) {
  extern void pthread_exit(void*) __attribute__((noreturn));
#ifdef __x86_64__
  /* Unicorn starts a thread with the x87 control word and mxcsr 0. */
  static const unsigned mxcsr = 0x1f80;

  __asm__ volatile("fninit\n\tldmxcsr %0" : : "m"(mxcsr));
#endif
#if defined(__i386__) || defined(__x86_64__) || defined(__arm64__)
  tsd_init(CUR);
#else
  tp_init(CUR);
#endif
  if (CUR->worker)
    introspect(1, CUR); /* PTHREAD_INTROSPECTION_THREAD_CREATE */
  introspect(2, CUR); /* PTHREAD_INTROSPECTION_THREAD_START */
  pthread_exit(fn(arg));
}

/* The struct of a new slot, from chunks of the mmap area (malloc takes locks of its own). Called with tlock held. */
static struct thr* thr_alloc(void) {
  static char* chunk;
  static size_t left;
  struct thr* t;

  if (left < sizeof *t) {
    void* p = mmap(0, 1 << 16, 3, 0x1002, -1, 0);

    if ((long)p == -1 || !p)
      return NULL;
    chunk = p;
    left = 1 << 16;
  }

  t = (struct thr*)chunk;
  chunk += (sizeof *t + 15) & ~(size_t)15; /* on 64-bit ARM a multiple of 4096, as the chunk */
  left -= (sizeof *t + 15) & ~(size_t)15;
  return t;
}

/* Give back the slot of a thread that did not start. Under tlock: once the slot is free, another pthread_create
   may take it. */
static void free_slot(struct thr* th) {
  mrun_lock(&tlock);
  th->tid = 0;
  th->state = 0;
  mrun_unlock(&tlock);
}

static int thread_create(unsigned long* t, const void* attr, void* (*fn)(void*), void* arg, int worker) {
  const struct attr* a = attr;
  int id, e;
  int detach = a && a->sig == SIG_ATTR && a->detach;
  size_t size = a && a->sig == SIG_ATTR ? a->stack : DEF_STACK;
  struct thr* th = NULL;

  size = (size + GRAIN - 1) & ~(size_t)(GRAIN - 1);

  /* A free slot: unused, or the thread has ended and nobody will join it. */
  mrun_lock(&tlock);
  for (id = 2; id <= MAXT; id++) {
    if (!T[id]) {
      th = thr_alloc();
      if (!th)
        id = MAXT + 1;
      else {
        T[id] = th;
        if (id > tmax)
          tmax = id;
      }
      break;
    }

    if (!T[id]->state || (T[id]->detached && !T[id]->tid)) {
      th = T[id];
      break;
    }
  }

  if (id > MAXT) {
    mrun_unlock(&tlock);
    return EAGAIN;
  }

  th->sig = SIG_THREAD;
  th->id = id;
  th->state = 1;
  th->detached = detach;
  th->tid = id;
  mrun_unlock(&tlock);
  /* A signal handler that ran while the thread before ended may have left something. */
  forget_thread(id);

  if (!th->stack || th->stack_size != size) {
#ifdef __LP64__
    void* p = mmap(0, size + GRAIN, 3, 0x1002, -1, 0);
#else
    void* p = mrun_map_low(0, size + GRAIN, 3, 0x1002, -1, 0);
#endif
    unsigned long base;

    if ((long)p == -1 || !p) {
      free_slot(th);
      return EAGAIN;
    }

    base = ((unsigned long)p + GRAIN - 1) & ~(GRAIN - 1);
    if ((base + size) >> GSHIFT > NOWNER) { /* beyond the table: give it back */
      munmap(p, size + GRAIN);
      free_slot(th);
      return EAGAIN;
    }

    /* The stack of another size stays mapped: the thread that ended may still run on it (the slot is free as soon as
       tid is 0), so it cannot be unmapped here. */
    unsigned long g = (unsigned long)th->stack >> GSHIFT, e = g + (th->stack_size >> GSHIFT);

    /* A fork by another thread can copy the process at any point here: the child must not take a stack for complete
       whose entries in OWNER are missing. */
    __atomic_store_n(&th->stack, NULL, SEQ);
    for (; g < e; g++)
      owner[g] = 0;
    for (g = base >> GSHIFT, e = g + (size >> GSHIFT); g < e; g++)
      owner[g] = (unsigned short)id;
    th->stack_size = size;
    __atomic_store_n(&th->stack, (void*)base, SEQ);
  }

  unsigned long block[6] = {(unsigned long)thread_main, (unsigned long)fn, (unsigned long)arg,
                            (unsigned long)th->stack, size, id};
  th->worker = worker;
  th->result = NULL;
  th->err = 0;
  th->cleanup = NULL;
  th->cancel_pending = th->cancel_off = th->cancel_async = 0;
  th->cwait = 0;
  th->name[0] = 0;
  memset(th->tsd, 0, sizeof th->tsd);
  th->starts++;
  th->sjlj = NULL;
  /* Darwin takes them from the attributes, whatever their inherit flag says (macOS 26). */
  th->policy = a && a->sig == SIG_ATTR ? a->policy : 1;
  th->priority = a && a->sig == SIG_ATTR ? a->priority : 31;
  th->qos = a && a->sig == SIG_ATTR ? a->qos : 0;
  if (th->qos < 0)
    th->qos = QOS_OPTED_OUT;
  th->qos_priority = a && a->sig == SIG_ATTR ? a->qos_priority : 0;
  if (!worker)
    introspect(1, th); /* PTHREAD_INTROSPECTION_THREAD_CREATE */
  __atomic_add_fetch(&mrun_threads, 1, SEQ);
  __atomic_add_fetch(&live, 1, SEQ);
  e = mrun_tnew(block);

  if (e) {
    __atomic_sub_fetch(&live, 1, SEQ);
    __atomic_sub_fetch(&mrun_threads, 1, SEQ);
    free_slot(th);
    return e;
  }
  *t = (unsigned long)th;
  return 0;
}

int pthread_create(unsigned long* t, const void* attr, void* (*fn)(void*), void* arg) {
  return thread_create(t, attr, fn, arg, 0);
}

/* The pthread_create of the threads that the library starts by itself: libdispatch (mrun-platform.h) and aio. */
int mrun_worker_create(unsigned long* t, const void* attr, void* (*fn)(void*), void* arg) {
  return thread_create(t, attr, fn, arg, 1);
}

/* The manager thread of libdispatch never ends. On macOS it is a worker of the kernel and does not keep a program running,
   so it does not count while IDLE: only another thread can give it work. kevent-local.c calls this under its lock: the
   thread that gives it work counts it again before it can end itself. Returns 1 if no other thread is left: the
   manager then calls mrun_manager_is_last without the lock. */
int mrun_manager_idle(int idle) {
  if (idle == manager_idle)
    return 0;
  manager_idle = idle;
  if (!idle) {
    __atomic_add_fetch(&live, 1, SEQ);
    return 0;
  }
  return !__atomic_sub_fetch(&live, 1, SEQ) && !__atomic_load_n(&last_ended, SEQ);
}

static void* ends(void* arg) {
  return arg;
}

/* A new thread calls exit(0) when it ends: the handlers can still use libdispatch, which needs its manager. */
void mrun_manager_is_last(void) {
  struct attr detached;
  unsigned long t;

  pthread_attr_init(&detached);
  detached.detach = 1;
  if (mrun_worker_create(&t, &detached, ends, NULL) && !__atomic_exchange_n(&last_ended, 1, SEQ))
    exit(0);
}

/* The thread of a pthread_t, NULL if there is none (never started, or joined). */
static struct thr* tptr(unsigned long t) {
  struct thr* th = (struct thr*)t;

  if (!th || (t & (sizeof(long) - 1)) || th->sig != SIG_THREAD)
    return NULL;
  if (th->id < 1 || th->id > MAXT || T[th->id] != th || !th->state)
    return NULL;
  return th;
}

#define PTHREAD_CANCELED ((void*)1)

void pthread_exit(void* r) {
  int id = mrun_tself();
  struct thr* th = T[id];

  if (mrun_mach_thread_exit)
    mrun_mach_thread_exit();
  /* The cleanup handlers run first, then the destructors of the keys. */
  while (th->cleanup) {
    struct cleanup* c = th->cleanup;

    th->cleanup = c->next;
    c->routine(c->arg);
  }

  /* Destructors of the keys: up to 4 rounds, as PTHREAD_DESTRUCTOR_ITERATIONS is 4 on Darwin.
     As in Apple's libpthread (_pthread_tsd_cleanup_key), the value of every key is set to NULL
     before its destructor runs, also for a key without a destructor. */
  for (int round = 0; round < 4; round++) {
    int again = 0;

    /* The keys of the program first, as on macOS: its destructors still see the locale of uselocale. */
    for (int n = 0; n < MAXKEYS; n++) {
      int i = (n + FIRSTKEY) % MAXKEYS;

      if (key_used[i] && th->tsd[i]) {
        void* v = th->tsd[i];
        th->tsd[i] = NULL;
        if (key_dtor[i]) {
          key_dtor[i](v);
          again = 1;
        }
      }
    }

    if (!again)
      break;
  }

  if (id != 1) {
    introspect(3, th); /* PTHREAD_INTROSPECTION_THREAD_TERMINATE */
    if (__atomic_load_n(&th->detached, SEQ))
      introspect(4, th); /* PTHREAD_INTROSPECTION_THREAD_DESTROY */
  }
  /* As on macOS, on the thread that ends last, after its destructors. */
  if (!__atomic_sub_fetch(&live, 1, SEQ) && !__atomic_exchange_n(&last_ended, 1, SEQ))
    exit(0);
  mrun_tls_free();
  if (id != 1)
    __atomic_sub_fetch(&mrun_threads, 1, SEQ);
  th->result = r;
  mrun_texit(&th->tid);
}

/* The child of fork (fork.c), with the locks held: the other threads do not exist. As on macOS 26, their pthread_t is
   not valid any more, and the calling thread stays the same, also when it is not the main thread. */
void mrun_threads_after_fork(void) {
  int self = (int)mrun_tself();

  for (int i = 1; i <= tmax; i++) {
    if (i != self) {
      T[i]->state = 0;
      T[i]->tid = 0;
      forget_thread(i);
    }
  }

  for (int i = 0; i < WAIT_BUCKETS; i++)
    waiters[i].n = 0;
  waiters_forks++;
  own_pid = 0;
  mrun_threads = self != 1;
  live = 1;
  last_ended = 0;
  manager_idle = 0;
}

/* --- cancellation --- */
/* Deferred only: a pending cancel takes effect at a cancellation point (pthread_testcancel, a wait of a condition
   variable, pthread_join, sleep, usleep, nanosleep), also when the thread is blocked in one. PTHREAD_CANCEL_ASYNCHRONOUS
   is accepted, but a thread that never reaches a cancellation point is not canceled. Blocking system calls such as
   read are no cancellation points. */
static void cancel_point(void) {
  struct thr* th = CUR;

  if (__atomic_load_n(&th->cancel_pending, SEQ) && !th->cancel_off) {
    th->cancel_pending = 0;
    pthread_exit(PTHREAD_CANCELED);
  }
}

/* mrun_fwait_sig for a cancellation point. A pending cancel ends the wait at once (returns 0: woken). */
static int cwait(volatile void* addr, unsigned val, unsigned long us) {
  struct thr* th = CUR;
  int r;

  __atomic_store_n(&th->cwait, (unsigned long)addr, SEQ);
  if (__atomic_load_n(&th->cancel_pending, SEQ) && !th->cancel_off)
    r = 0;
  else
    r = mrun_fwait_sig(addr, val, us);
  __atomic_store_n(&th->cwait, 0, SEQ);
  return r;
}

void pthread_testcancel(void) {
  cancel_point();
}

int pthread_setcancelstate(int state, int* old) {
  struct thr* th = CUR;

  if (state != 0 && state != 1)
    return EINVAL;
  if (old)
    *old = th->cancel_off ? 0 : 1;
  th->cancel_off = !state;
  return 0;
}

int pthread_setcanceltype(int type, int* old) {
  struct thr* th = CUR;

  if (type != 0 && type != 2)
    return EINVAL;
  if (old)
    *old = th->cancel_async ? 0 : 2;
  th->cancel_async = !type;
  return 0;
}

int pthread_cancel(unsigned long t) {
  struct thr* th = tptr(t);

  if (!th || !th->tid)
    return ESRCH;
  __atomic_store_n(&th->cancel_pending, 1, SEQ);

  /* The target may be in a wait that it entered after it looked at the flag: wake it again until it has left the wait.
     A thread that has disabled cancellation goes back to waiting, so stop for it. */
  for (int i = 0; i < 1000000 && th->tid && !th->cancel_off; i++) {
    unsigned long a = __atomic_load_n(&th->cwait, SEQ);

    if (!a)
      break;
    mrun_fwake((volatile void*)a, -1);
    mrun_tyield();
  }
  return 0;
}

int pthread_join(unsigned long t, void** r) {
  struct thr* th = tptr(t);
  int tid;

  if (!th)
    return ESRCH;
  if (th == CUR)
    return EDEADLK;
  if (th->detached)
    return EINVAL;

  cancel_point();
  while ((tid = __atomic_load_n(&th->tid, ACQ))) {
    cwait(&th->tid, tid, NOTIMEOUT);
    cancel_point();
  }

  mrun_lock(&tlock);
  if (th->state != 1 || th->detached) { /* another thread has joined or detached it */
    mrun_unlock(&tlock);
    return ESRCH;
  }

  if (r)
    *r = th->result;
  th->state = 0;
  mrun_unlock(&tlock);
  introspect(4, th); /* PTHREAD_INTROSPECTION_THREAD_DESTROY */
  return 0;
}

int pthread_detach(unsigned long t) {
  struct thr* th = tptr(t);
  int e = 0;

  if (!th)
    return ESRCH;
  mrun_lock(&tlock);
  if (th->state != 1)
    e = ESRCH;
  else if (th->detached)
    e = EINVAL;
  else if (!th->tid)
    th->state = 0; /* it has ended */
  else
    th->detached = 1;
  mrun_unlock(&tlock);
  if (!e && !th->state)
    introspect(4, th); /* PTHREAD_INTROSPECTION_THREAD_DESTROY */
  return e;
}

void* pthread_self(void) {
  return CUR;
}

int pthread_equal(unsigned long a, unsigned long b) {
  return a == b;
}

int pthread_main_np(void) {
  return mrun_tself() == 1;
}

int pthread_threadid_np(unsigned long t, uint64_t* id) {
  struct thr* th = t ? tptr(t) : CUR;

  if (!th)
    return ESRCH;
  /* Darwin's thread ids are unique in the whole system, the thread numbers only in the process. The number is the low
     half: sanitizer reports print the id as an int. */
  *id = (uint64_t)getpid() << 32 | (unsigned)th->id;
  return 0;
}

/* The number of thread T, which is the Mach port that mach_thread_self returns for it. */
unsigned mrun_thread_number(unsigned long t) {
  struct thr* th = t ? tptr(t) : CUR;

  return th ? (unsigned)th->id : 0;
}

int pthread_setname_np(const char* name) {
  strncpy(CUR->name, name, sizeof CUR->name - 1);
  CUR->name[sizeof CUR->name - 1] = 0;
  return 0;
}

int pthread_getname_np(unsigned long t, char* name, size_t len) {
  struct thr* th = tptr(t);

  if (!th)
    return ESRCH;
  if (len) { /* a name that does not fit is cut off */
    strncpy(name, th->name, len - 1);
    name[len - 1] = 0;
  }
  return 0;
}

int sched_yield(void) {
  mrun_tyield();
  return 0;
}

/* --- time --- */
extern int gettimeofday(struct timeval*, void*);

/* Nanoseconds from now to an absolute time of a timespec of CLOCK_REALTIME. With --fixed-clock the clocks stand
   still: gettimeofday starts at 0, clock_gettime (arm64, x86_64) at a large value, and the deadline says which one it
   came from. With green threads waits run on a virtual clock in the loader, so a long wait costs nothing when no
   thread can run. */
static unsigned long long rel_ns(const struct timespec* ts) {
  long long sec = ts->tv_sec, abs, now;
  uint64_t ns;

  if (sec < 0)
    return 0;
  if (sec > MAX_SECONDS)
    sec = MAX_SECONDS;
  abs = sec * 1000000 + ts->tv_nsec / 1000;
  if (mrun_clock_ns(0, &ns) == 0) {
    uint64_t deadline = (uint64_t)sec * 1000000000u + (uint64_t)ts->tv_nsec;

    return deadline > ns ? deadline - ns : 0;
  }

  struct timeval tv;
  gettimeofday(&tv, NULL);
  now = (long long)tv.tv_sec * 1000000 + tv.tv_usec;
#if defined(__aarch64__) || defined(__x86_64__)
  struct timespec c;
  clock_gettime(0, &c);

  if (abs >= 500000LL * 1000000)
    now = (long long)c.tv_sec * 1000000 + c.tv_nsec / 1000;
#endif
  return abs > now ? (unsigned long long)(abs - now) * 1000 : 0;
}

/* Returns the nanoseconds that were left when a signal ended the sleep, or 0. */
static unsigned long long sleep_ns(unsigned long long ns) {
  volatile int word = 0; /* nobody wakes it but pthread_cancel: the wait ends with the timeout or a signal */
  uint64_t t0 = 0, t1 = 0;
  int clock = mrun_clock_ns(6, &t0) == 0, r;

  cancel_point();
  r = wait_long(cwait, &word, 0, ns);
  cancel_point();
  if (r != 3)
    return 0;
  if (!clock || mrun_clock_ns(6, &t1) != 0) /* --fixed-clock: no time has passed */
    return ns;
  return t1 - t0 >= ns ? 1 : ns - (t1 - t0);
}

int usleep(unsigned us) {
  if (sleep_ns(us * 1000ULL)) {
    errno = EINTR;
    return -1;
  }
  return 0;
}

/* The seconds that are left, rounded to the nearest, when a signal ended the sleep (as Darwin's sleep). */
unsigned sleep(unsigned s) {
  unsigned long long left = sleep_ns(s * 1000000000ULL);

  return (unsigned)((left + 500000000) / 1000000000);
}

int nanosleep(const struct timespec* req, struct timespec* rem) {
  unsigned long long left;

  if (req->tv_sec < 0 || req->tv_nsec < 0 || req->tv_nsec >= 1000000000) {
    errno = EINVAL;
    return -1;
  }

  if (!req->tv_sec && !req->tv_nsec) {
    mrun_tyield();
    left = 0;
  } else {
    long long sec = (long long)req->tv_sec > MAX_SECONDS ? MAX_SECONDS : req->tv_sec;

    left = sleep_ns(sec * 1000000000ULL + req->tv_nsec);
  }
  if (rem) {
    rem->tv_sec = (time_t)(left / 1000000000);
    rem->tv_nsec = (long)(left % 1000000000);
  }
  if (left) {
    errno = EINTR;
    return -1;
  }
  return 0;
}

/* --- mutexes --- */
struct mtx {
  long sig;
  volatile int lock; /* the futex word: 0 free, 1 locked, 2 locked with waiters */
  int count, type, shared;
  struct holder owner; /* LOW is 0 while the mutex is free */
}; /* type: 0 normal, 1 errorcheck, 2 recursive */

/* pthread_mutexattr_t is the signature and 8 bytes (32-bit) or 8 + 8 bytes. */
struct mattr {
  long sig;
  unsigned char type, pshared, protocol, policy;
  short prioceiling;
};

#define SIG_MUTEX 0x32AAABA7
#define SIG_ERRORCHECK 0x32AAABA1
#define SIG_RECURSIVE 0x32AAABA2

int pthread_mutexattr_init(void* a) {
  struct mattr* p = a;

  p->sig = 0x4D555458;
  p->type = 0;
  p->pshared = 2; /* PTHREAD_PROCESS_PRIVATE */
  p->protocol = 0; /* PTHREAD_PRIO_NONE */
  p->policy = 1;  /* _PTHREAD_MUTEX_POLICY_FAIRSHARE */
  p->prioceiling = 0;
  return 0;
}

int pthread_mutexattr_destroy(void* a) {
  ((struct mattr*)a)->sig = 0;
  return 0;
}

int pthread_mutexattr_settype(void* a, int t) {
  /* Darwin: PTHREAD_MUTEX_NORMAL 0, ERRORCHECK 1, RECURSIVE 2. */
  if (t < 0 || t > 2)
    return EINVAL;
  ((struct mattr*)a)->type = (unsigned char)t;
  return 0;
}

int pthread_mutexattr_gettype(const void* a, int* t) {
  *t = ((const struct mattr*)a)->type;
  return 0;
}

int pthread_mutexattr_getpshared(const void* a, int* v) {
  *v = ((const struct mattr*)a)->pshared;
  return 0;
}

int pthread_mutexattr_setpshared(void* a, int v) {
  if (v != 1 && v != 2)
    return EINVAL;
  ((struct mattr*)a)->pshared = (unsigned char)v;
  return 0;
}

int pthread_mutexattr_getprotocol(const void* a, int* v) {
  *v = ((const struct mattr*)a)->protocol;
  return 0;
}

int pthread_mutexattr_setprotocol(void* a, int v) {
  if (v < 0 || v > 2) /* PTHREAD_PRIO_NONE, INHERIT, PROTECT */
    return EINVAL;
  ((struct mattr*)a)->protocol = (unsigned char)v;
  return 0;
}

int pthread_mutexattr_getprioceiling(const void* a, int* v) {
  *v = ((const struct mattr*)a)->prioceiling;
  return 0;
}

int pthread_mutexattr_setprioceiling(void* a, int v) {
  if (v < -32768 || v > 32767)
    return EINVAL;
  ((struct mattr*)a)->prioceiling = (short)v;
  return 0;
}

int pthread_mutexattr_getpolicy_np(const void* a, int* v) {
  *v = ((const struct mattr*)a)->policy;
  return 0;
}

int pthread_mutexattr_setpolicy_np(void* a, int v) {
  if (v != 1 && v != 3) /* FAIRSHARE_NP, FIRSTFIT_NP */
    return EINVAL;
  ((struct mattr*)a)->policy = (unsigned char)v;
  return 0;
}

int pthread_mutex_getprioceiling(const void* m, int* v) {
  (void)m;
  *v = 0;
  return 0;
}

int pthread_mutex_setprioceiling(void* m, int v, int* old) {
  (void)m;
  (void)v;
  *old = 0;
  return 0;
}

int pthread_mutex_init(void* m, const void* attr) {
  struct mtx* p = m;
  p->sig = SIG_MUTEX;
  p->lock = p->count = 0;
  p->owner.low = p->owner.high = 0;
  p->type = attr ? ((const struct mattr*)attr)->type : 0;
  p->shared = attr && ((const struct mattr*)attr)->pshared == 1;
  return 0;
}

int pthread_mutex_destroy(void* m) {
  struct mtx* p = m;

  if (p->sig != SIG_MUTEX && p->sig != SIG_ERRORCHECK && p->sig != SIG_RECURSIVE)
    return EINVAL;
  if (__atomic_load_n(&p->lock, ACQ))
    return EBUSY;
  p->sig = 0;
  return 0;
}

/* A static initializer of the error checking or recursive kind turns into the type on first use. The other
   words are 0 in the initializer, so two threads that do this at the same time write the same values. */
static struct mtx* mprep(void* m) {
  struct mtx* p = m;
  long sig = p->sig;

  if (sig == SIG_ERRORCHECK || sig == SIG_RECURSIVE) {
    p->type = sig == SIG_RECURSIVE ? 2 : 1;
    p->sig = SIG_MUTEX;
  }

  return p;
}

int pthread_mutex_trylock(void* m) {
  struct mtx* p = mprep(m);
  struct holder me = self_owner(p->shared);
  int c = 0;

  if (p->type == 2 && is_owner(&p->owner, &me)) {
    p->count++;
    return 0;
  }

  if (!__atomic_compare_exchange_n(&p->lock, &c, 1, 0, ACQ, __ATOMIC_RELAXED))
    return EBUSY;
  set_owner(&p->owner, &me);
  p->count = 1;
  return 0;
}

int pthread_mutex_lock(void* m) {
  struct mtx* p = mprep(m);
  struct holder me = self_owner(p->shared); /* before the lock is taken, which keeps the time with it short */

  if (p->type && is_owner(&p->owner, &me)) {
    if (p->type == 2) {
      p->count++;
      return 0;
    }

    return EDEADLK;
  }

  mrun_lock_user(&p->lock); /* a self-deadlock of a normal mutex ends in the deadlock report of the loader (green threads) */
  set_owner(&p->owner, &me);
  p->count = 1;
  return 0;
}

static void mutex_free(struct mtx* p) {
  if (__atomic_exchange_n(&p->lock, 0, REL) == 2) {
    fwake(&p->lock, 1, p->shared);
    yield_to_woken();
  }
}

int pthread_mutex_unlock(void* m) {
  struct mtx* p = mprep(m);

  if (p->type && !owned(&p->owner, p->shared))
    return EPERM;
  if (!p->owner.low)
    return 0;
  if (--p->count > 0)
    return 0;
  p->owner.low = 0;
  mutex_free(p);
  return 0;
}

/* The attributes of condition variables and rwlocks: the signature and a word for the sharing, 1 is
   PTHREAD_PROCESS_SHARED, 2 PTHREAD_PROCESS_PRIVATE. */
struct pattr {
  long sig;
  int pshared;
};

/* --- condition variables --- */
/* The word after the signature counts the signals. A waiter reads it before it releases the mutex and sleeps
   while it is unchanged, so a signal between the release and the sleep is not lost. */
struct cnd {
  long sig;
  volatile int seq;
  int shared;
};

int pthread_cond_init(void* c, const void* a) {
  ((struct cnd*)c)->sig = 0x3CB0B1BB;
  ((struct cnd*)c)->seq = 0;
  ((struct cnd*)c)->shared = a && ((const struct pattr*)a)->pshared == 1;
  return 0;
}

int pthread_cond_destroy(void* c) {
  (void)c;
  return 0;
}

int pthread_cond_signal(void* c) {
  struct cnd* p = c;
  __atomic_add_fetch(&p->seq, 1, SEQ);
  fwake(&p->seq, 1, p->shared);
  return 0;
}

int pthread_cond_broadcast(void* c) {
  struct cnd* p = c;
  __atomic_add_fetch(&p->seq, 1, SEQ);
  fwake(&p->seq, -1, p->shared);
  return 0;
}

static int cond_wait(void* c, void* m, unsigned long long ns) {
  struct cnd* cv = c;
  struct mtx* p = mprep(m);
  struct holder me = self_owner(p->shared);
  int count = p->count, r;

  if (!is_owner(&p->owner, &me))
    return EPERM;
  cancel_point(); /* with the mutex held, as a cleanup handler expects it */
  int seq = __atomic_load_n(&cv->seq, SEQ);

  p->owner.low = 0;
  mutex_free(p);
  r = wait_long(cwait, &cv->seq, seq, ns);
  mrun_lock_user(&p->lock);
  set_owner(&p->owner, &me);
  p->count = count;
  cancel_point();
  return r == 1 ? ETIMEDOUT : 0;
}

int pthread_cond_wait(void* c, void* m) {
  return cond_wait(c, m, FOREVER);
}

int pthread_cond_timedwait(void* c, void* m, const struct timespec* t) {
  if (t->tv_nsec < 0 || t->tv_nsec >= 1000000000)
    return EINVAL;
  return cond_wait(c, m, rel_ns(t));
}

int pthread_cond_timedwait_relative_np(void* c, void* m, const struct timespec* t) {
  long long sec = (long long)t->tv_sec > MAX_SECONDS ? MAX_SECONDS : t->tv_sec;

  return cond_wait(c, m, sec < 0 ? 0 : (unsigned long long)sec * 1000000000u + (unsigned long long)t->tv_nsec);
}

/* --- once --- */
struct once {
  long sig;
  volatile int state;
}; /* 0 new, 1 running, 2 done */

/* The initializer did not return: the next caller, or one that waits, runs it again. */
static void once_abandoned(void* o) {
  struct once* p = o;

  __atomic_store_n(&p->state, 0, REL);
  mrun_fwake(&p->state, -1);
}

/* An exception left the initializer (pthread-stubs.c is built with -fexceptions, see build.sh): the handler is still
   on the list. pthread_exit and cancellation do not unwind; they run the handlers of the list. */
static void once_unwound(struct cleanup* c) {
  struct thr* th = CUR;

  if (th->cleanup == c) {
    th->cleanup = c->next;
    c->routine(c->arg);
  }
}

static void once_run(struct once* p, void (*fn)(void)) {
  struct thr* th = CUR;
  __attribute__((cleanup(once_unwound))) struct cleanup c = {once_abandoned, p, th->cleanup};

  th->cleanup = &c;
  fn();
  th->cleanup = c.next;
  __atomic_store_n(&p->state, 2, REL);
  mrun_fwake(&p->state, -1);
}

int pthread_once(void* o, void (*fn)(void)) {
  struct once* p = o;

  for (;;) {
    int s = __atomic_load_n(&p->state, ACQ);

    if (s == 0 && __atomic_compare_exchange_n(&p->state, &s, 1, 0, ACQ, __ATOMIC_RELAXED)) {
      once_run(p, fn);
      return 0;
    }
    if (s == 1)
      mrun_fwait_sig(&p->state, 1, NOTIMEOUT);
    else if (s != 0)
      return 0;
  }
}

/* --- read-write locks --- */
/* state: -1 held by a writer, otherwise the number of readers. Every change wakes the waiters, which look again. */
struct rw {
  long sig;
  volatile int state;
  int shared;
  struct holder writer; /* LOW is 0 without one */
};

int pthread_rwlock_init(void* l, const void* a) {
  struct rw* p = l;

  p->sig = 0x2DA8B3B4;
  p->state = 0;
  p->writer.low = p->writer.high = 0;
  p->shared = a && ((const struct pattr*)a)->pshared == 1;
  return 0;
}

int pthread_rwlock_destroy(void* l) {
  struct rw* p = l;

  return __atomic_load_n(&p->state, ACQ) ? EBUSY : 0;
}

int pthread_rwlock_tryrdlock(void* l) {
  struct rw* p = l;
  int s = __atomic_load_n(&p->state, ACQ);

  while (s >= 0)
    if (__atomic_compare_exchange_n(&p->state, &s, s + 1, 0, ACQ, __ATOMIC_RELAXED))
      return 0;
  return owned(&p->writer, p->shared) ? EDEADLK : EBUSY; /* macOS: EDEADLK when the caller is the writer */
}

int pthread_rwlock_trywrlock(void* l) {
  struct rw* p = l;
  struct holder me = self_owner(p->shared);
  int s = 0;

  if (!__atomic_compare_exchange_n(&p->state, &s, -1, 0, ACQ, __ATOMIC_RELAXED))
    return s < 0 && is_owner(&p->writer, &me) ? EDEADLK : EBUSY; /* macOS: EDEADLK when the caller is the writer */
  set_owner(&p->writer, &me);
  return 0;
}

int pthread_rwlock_rdlock(void* l) {
  struct rw* p = l;

  for (;;) {
    int s = __atomic_load_n(&p->state, ACQ);

    if (s < 0) {
      if (owned(&p->writer, p->shared))
        return EDEADLK;
      mrun_fwait_sig(&p->state, s, NOTIMEOUT);
    } else if (__atomic_compare_exchange_n(&p->state, &s, s + 1, 0, ACQ, __ATOMIC_RELAXED))
      return 0;
  }
}

int pthread_rwlock_wrlock(void* l) {
  struct rw* p = l;
  struct holder me = self_owner(p->shared);

  for (;;) {
    int s = __atomic_load_n(&p->state, ACQ);

    if (s) {
      if (s < 0 && is_owner(&p->writer, &me))
        return EDEADLK;
      mrun_fwait_sig(&p->state, s, NOTIMEOUT);
      continue;
    }

    if (__atomic_compare_exchange_n(&p->state, &s, -1, 0, ACQ, __ATOMIC_RELAXED))
      break;
  }

  set_owner(&p->writer, &me);
  return 0;
}

int pthread_rwlock_unlock(void* l) {
  struct rw* p = l;
  int s = __atomic_load_n(&p->state, ACQ);

  if (s < 0) {
    p->writer.low = 0;
    __atomic_store_n(&p->state, 0, REL);
  } else if (s > 0) {
    while (!__atomic_compare_exchange_n(&p->state, &s, s - 1, 0, REL, __ATOMIC_RELAXED))
      ;
    if (s > 1)
      return 0;
  } else {
    return 0; /* macOS accepts the unlock of a lock that nobody holds */
  }

  fwake(&p->state, -1, p->shared);
  return 0;
}

/* --- attributes of condition variables and rwlocks, and the rest of the thread interface --- */
int pthread_condattr_init(void* a) {
  ((struct pattr*)a)->sig = 0x434E4441;
  ((struct pattr*)a)->pshared = 2;
  return 0;
}

int pthread_condattr_destroy(void* a) {
  ((struct pattr*)a)->sig = 0;
  return 0;
}

int pthread_condattr_getpshared(const void* a, int* v) {
  *v = ((const struct pattr*)a)->pshared;
  return 0;
}

int pthread_condattr_setpshared(void* a, int v) {
  if (v != 1 && v != 2)
    return EINVAL;
  ((struct pattr*)a)->pshared = v;
  return 0;
}

int pthread_rwlockattr_init(void* a) {
  ((struct pattr*)a)->sig = 0x2DA8B3B0;
  ((struct pattr*)a)->pshared = 2;
  return 0;
}

int pthread_rwlockattr_destroy(void* a) {
  ((struct pattr*)a)->sig = 0;
  return 0;
}

int pthread_rwlockattr_getpshared(const void* a, int* v) {
  *v = ((const struct pattr*)a)->pshared;
  return 0;
}

int pthread_rwlockattr_setpshared(void* a, int v) {
  return pthread_condattr_setpshared(a, v);
}

int pthread_kill(unsigned long t, int sig) {
  extern int mrun_pthread_kill(unsigned long thread, int sig); /* the thread number (signals/signals.cpp) */
  struct thr* th = tptr(t);
  int r;

  if (!th || !th->tid)
    return ESRCH;
  if (sig < 0 || sig >= 32)
    return EINVAL;
  if (!sig)
    return 0;
  r = mrun_pthread_kill(th->id, sig);
  return r < 0 ? -r : 0;
}

/* Wakes every waiter: a waiter of Darwin's condition variables wakes up for the signal of another thread too, as POSIX
   allows spurious wakeups. */
int pthread_cond_signal_thread_np(void* c, unsigned long t) {
  (void)t;
  return pthread_cond_broadcast(c);
}

int pthread_yield_np(void) {
  mrun_tyield();
  return 0;
}

/* MAP_JIT memory stays writable and executable for every thread, as on Intel Macs (macOS 26 returns 0 from
   pthread_jit_write_protect_supported_np there), so the switches between writing and executing do nothing. GCC's
   heap trampolines for nested functions call pthread_jit_write_protect_np. */
void pthread_jit_write_protect_np(int enabled) {
  (void)enabled;
}

int pthread_jit_write_protect_supported_np(void) {
  return 0;
}

int pthread_jit_write_with_callback_np(int (*callback)(void*), void* ctx) {
  return callback(ctx);
}

void pthread_jit_write_freeze_callbacks_np(void) {
}

int pthread_is_threaded_np(void) {
  return mrun_threads != 0;
}

int pthread_cpu_number_np(unsigned long* n) {
  *n = 0;
  return 0;
}

int pthread_getconcurrency(void) {
  return 0;
}

int pthread_setconcurrency(int n) {
  return n < 0 ? EINVAL : 0;
}

/* Any priority is taken, as on macOS 26. */
int pthread_setschedparam(unsigned long t, int policy, const int* param) {
  struct thr* th = tptr(t);

  if (!th)
    return ESRCH;
  if (!POLICY_OK(policy))
    return EINVAL;
  th->policy = policy;
  th->priority = *param;
  th->qos = QOS_OPTED_OUT;
  th->qos_priority = 0;
  return 0;
}

int pthread_getschedparam(unsigned long t, int* policy, int* param) {
  struct thr* th = tptr(t);

  if (!th)
    return ESRCH;
  *policy = th->policy;
  *param = th->priority;
  return 0;
}

/* The stack of a thread, the high address and the size. The main thread has the stack of the loader: its size is the
   8 MB that Darwin gives it, and the address is the top of the page that holds the stack pointer. */
size_t pthread_get_stacksize_np(unsigned long t) {
  struct thr* th = tptr(t);

  if (th && !th->stack) {
    struct rlimit r; /* the size that the loader gave the main thread */

    return getrlimit(RLIMIT_STACK, &r) ? (size_t)8 << 20 : (size_t)r.rlim_cur;
  }
  return th ? th->stack_size : 0;
}

void* pthread_get_stackaddr_np(unsigned long t) {
  struct thr* th = tptr(t);

  if (!th)
    return NULL;
  return th->stack ? (char*)th->stack + th->stack_size : (void*)MRUN_STACK_TOP;
}

/* --- __ulock and os_sync (libc++ waits and wakes with these) --- */
static int differs(const void* a, uint64_t v, size_t size) {
  switch (size) {
    case 8:
      return *(const volatile uint64_t*)a != v;
    case 2:
      return *(const volatile uint16_t*)a != (uint16_t)v;
    case 1:
      return *(const volatile uint8_t*)a != (uint8_t)v;
    default:
      return *(const volatile uint32_t*)a != (uint32_t)v;
  }
}

/* Wait while the SIZE bytes at ADDR equal V: 0 woken or changed, ETIMEDOUT (NS = FOREVER: no limit), EINTR after a signal. The loader waits
   on words of 4 bytes. A wait on another size waits on the first 4 bytes and looks again every 10 ms, because
   a change of the other bytes alone does not end the wait of the futex. */
static int wait_addr(void* addr, uint64_t v, size_t size, unsigned long long ns) {
  if (differs(addr, v, size))
    return 0;
  if (size == 4) {
    int r = wait_long(mrun_fwait_sig, addr, (unsigned)v, ns);

    return r == 1 ? ETIMEDOUT : r == 3 ? EINTR : 0;
  }

  for (;;) {
    unsigned long slice = ns != FOREVER && ns < 10000000 ? mrun_wait_us(ns) : 10000;
    int r = mrun_fwait_sig(addr, *(volatile unsigned*)addr, slice);

    if (r == 3)
      return EINTR;
    if (r != 1 || differs(addr, v, size))
      return 0;
    if (ns != FOREVER) {
      ns -= ns < slice * 1000ull ? ns : slice * 1000ull;
      if (!ns)
        return ETIMEDOUT;
    }
  }
}

/* With ULF_NO_ERRNO in OP, __ulock_wait and __ulock_wake return a failure as the negated error, else as -1 with errno. */
static int ulock_result(unsigned op, int error) {
  if (!error)
    return 0;
  if (op & 0x01000000) /* ULF_NO_ERRNO */
    return -error;
  errno = error;
  return -1;
}

/* The low byte of OP: UL_COMPARE_AND_WAIT 1, UL_COMPARE_AND_WAIT_SHARED 3, UL_COMPARE_AND_WAIT64 5 and
   UL_COMPARE_AND_WAIT64_SHARED 6. */
int __ulock_wait(unsigned op, void* addr, unsigned long long v, unsigned t) {
  return ulock_result(op, wait_addr(addr, v, (op & 0xff) >= 5 ? 8 : 4, t ? t * 1000ull : FOREVER));
}

int __ulock_wake(unsigned op, void* addr, unsigned long long v) {
  (void)v;
  return ulock_result(op, fwake(addr, op & 0x100 ? -1 : 1, (op & 0xff) == 3 || (op & 0xff) == 6) ? 0 : ENOENT);
}

static int sync_wait(void* a, unsigned long long v, size_t s, unsigned long long ns) {
  int e = wait_addr(a, v, s, ns);

  if (!e)
    return 0;
  errno = e;
  return -1;
}

int os_sync_wait_on_address(void* a, unsigned long long v, size_t s, unsigned long f) {
  (void)f;
  return sync_wait(a, v, s, FOREVER);
}

int os_sync_wait_on_address_with_timeout(void* a, unsigned long long v, size_t s, unsigned long f,
                                         unsigned c, unsigned long long ns) {
  (void)f;
  (void)c;
  return sync_wait(a, v, s, ns == FOREVER ? FOREVER - 1 : ns);
}

int os_sync_wake_by_address_any(void* a, size_t s, unsigned long f) {
  (void)s;

  if (fwake(a, 1, f & 1)) /* OS_SYNC_WAKE_BY_ADDRESS_SHARED */
    return 0;
  errno = ENOENT;
  return -1;
}

int os_sync_wake_by_address_all(void* a, size_t s, unsigned long f) {
  (void)s;

  if (fwake(a, -1, f & 1))
    return 0;
  errno = ENOENT;
  return -1;
}

/* --- quality of service (<pthread/qos.h>, <sys/qos.h>) ---
   The classes are stored and answered; nothing schedules by them. The main thread and a thread without a requested
   class have QOS_DEFAULT (QOS_CLASS_DEFAULT). The behaviour is that of macOS 26. */
#define QOS_DEFAULT 0x15

static int qos_ok(unsigned qos, int priority) {
  return (qos == 0x21 || qos == 0x19 || qos == 0x15 || qos == 0x11 || qos == 0x09 || qos == 0x05) && priority <= 0 &&
         priority >= -15;
}

static unsigned qos_of(int qos) {
  return !qos ? QOS_DEFAULT : qos < 0 ? 0 : (unsigned)qos;
}

unsigned qos_class_self(void) {
  return qos_of(CUR->qos);
}

unsigned qos_class_main(void) {
  return QOS_DEFAULT;
}

int pthread_set_qos_class_self_np(unsigned qos, int priority) {
  if (!qos_ok(qos, priority))
    return EINVAL;
  if (CUR->qos < 0)
    return EPERM;
  CUR->qos = (int)qos;
  CUR->qos_priority = priority;
  return 0;
}

int pthread_get_qos_class_np(unsigned long t, unsigned* qos, int* priority) {
  struct thr* th = tptr(t);

  if (!th)
    return ESRCH;
  if (qos)
    *qos = qos_of(th->qos);
  if (priority)
    *priority = th->qos_priority;
  return 0;
}

/* A class or priority that does not exist sets QOS_CLASS_UNSPECIFIED and is no error. */
int pthread_attr_set_qos_class_np(void* a, unsigned qos, int priority) {
  if (!ATTR_OK(a) || ATTR(a)->qos == QOS_FIXED_SCHED)
    return EINVAL;

  int ok = qos_ok(qos, priority);

  ATTR(a)->qos = ok ? (int)qos : QOS_OPTED_OUT;
  ATTR(a)->qos_priority = ok ? priority : 0;
  return 0;
}

int pthread_attr_get_qos_class_np(const void* a, unsigned* qos, int* priority) {
  if (!ATTR_OK(a))
    return EINVAL;
  if (qos)
    *qos = CATTR(a)->qos > 0 ? (unsigned)CATTR(a)->qos : 0;
  if (priority)
    *priority = CATTR(a)->qos_priority;
  return 0;
}

/* An override does not change the class that the queries report: the object only has to exist until the end. */
void* pthread_override_qos_class_start_np(unsigned long t, unsigned qos, int priority) {
  if (!tptr(t) || !qos_ok(qos, priority)) {
    errno = !tptr(t) ? ESRCH : EINVAL;
    return NULL;
  }

  return malloc(1);
}

int pthread_override_qos_class_end_np(void* override) {
  if (!override)
    return EINVAL;
  free(override);
  return 0;
}

void* pthread_from_mach_thread_np(unsigned thread) {
  return mrun_thread_runs(thread) ? T[thread] : NULL;
}
