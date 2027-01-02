/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The atomics of <libkern/OSAtomic.h> from before C11: OSAtomic*, OSMemoryBarrier, OSSpinLock and the atomic
   queues. The declarations are not taken from the SDK: its header defines some of the functions inline, and which
   ones depends on the SDK and the minimum version. selftest/libc-atomic-old.c checks them against it. On armv6 the
   64-bit ones end in atomic8-armv6.c. */
#include <TargetConditionals.h>
#include <mrun-fork.h>
#include <sched.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* int64_t is only 4 byte aligned on i386: with the alignment Clang needs no library call. */
typedef int64_t __attribute__((aligned(8))) atomic64;

#define BOTH(ret, name, params, body)                  \
  ret name params {                                    \
    const int order = __ATOMIC_RELAXED;                \
    body                                               \
  }                                                    \
  ret name##Barrier params {                           \
    const int order = __ATOMIC_SEQ_CST;                \
    body                                               \
  }

BOTH(int32_t, OSAtomicAdd32, (int32_t v, volatile int32_t* p), return __atomic_add_fetch(p, v, order);)
BOTH(int32_t, OSAtomicIncrement32, (volatile int32_t * p), return __atomic_add_fetch(p, 1, order);)
BOTH(int32_t, OSAtomicDecrement32, (volatile int32_t * p), return __atomic_sub_fetch(p, 1, order);)
BOTH(int64_t, OSAtomicAdd64, (int64_t v, volatile atomic64* p), return __atomic_add_fetch(p, v, order);)
BOTH(int64_t, OSAtomicIncrement64, (volatile atomic64 * p), return __atomic_add_fetch(p, (int64_t)1, order);)
BOTH(int64_t, OSAtomicDecrement64, (volatile atomic64 * p), return __atomic_add_fetch(p, (int64_t)-1, order);)

/* And32 and friends return the new value, the Orig variants the old one. */
#define LOGIC(name, op)                                                                                    \
  BOTH(int32_t, OSAtomic##name##32, (uint32_t m, volatile uint32_t * p), return __atomic_##op##_fetch(p, m, order);) \
  int32_t OSAtomic##name##32Orig(uint32_t m, volatile uint32_t* p) {                                       \
    return __atomic_fetch_##op(p, m, __ATOMIC_RELAXED);                                                    \
  }                                                                                                        \
  int32_t OSAtomic##name##32OrigBarrier(uint32_t m, volatile uint32_t* p) {                                \
    return __atomic_fetch_##op(p, m, __ATOMIC_SEQ_CST);                                                    \
  }
LOGIC(And, and)
LOGIC(Or, or)
LOGIC(Xor, xor)

#define CAS(name, type, ptype)                                                        \
  BOTH(bool, name, (type old, type new_, ptype p),                                    \
       return __atomic_compare_exchange_n(p, &old, new_, false, order, __ATOMIC_RELAXED);)
CAS(OSAtomicCompareAndSwap32, int32_t, volatile int32_t*)
CAS(OSAtomicCompareAndSwap64, int64_t, volatile atomic64*)
CAS(OSAtomicCompareAndSwapInt, int, volatile int*)
CAS(OSAtomicCompareAndSwapLong, long, volatile long*)
CAS(OSAtomicCompareAndSwapPtr, void*, void* volatile*)

/* Bit n is 0x80 >> (n & 7) of the byte at n >> 3; the old value of the bit is returned. */
BOTH(bool, OSAtomicTestAndSet, (uint32_t n, volatile void* p),
     uint8_t bit = 0x80 >> (n & 7);
     return __atomic_fetch_or((volatile uint8_t*)p + (n >> 3), bit, order) & bit;)
BOTH(bool, OSAtomicTestAndClear, (uint32_t n, volatile void* p),
     uint8_t bit = 0x80 >> (n & 7);
     return __atomic_fetch_and((volatile uint8_t*)p + (n >> 3), (uint8_t)~bit, order) & bit;)

void OSMemoryBarrier(void) {
  __atomic_thread_fence(__ATOMIC_SEQ_CST);
}

/* ---- spin locks: 0 is unlocked ---- */
bool OSSpinLockTry(volatile int32_t* l) {
  return !__atomic_exchange_n(l, 1, __ATOMIC_ACQUIRE);
}

/* This code is never preempted by the green threads: the holder runs only if the waiter yields. */
void OSSpinLockLock(volatile int32_t* l) {
  while (!OSSpinLockTry(l))
    sched_yield();
}

void OSSpinLockUnlock(volatile int32_t* l) {
  __atomic_store_n(l, 0, __ATOMIC_RELEASE);
}

/* What newer SDKs turn the three names into (OSSPINLOCK_USE_INLINED_TRANSPARENT). */
bool _os_nospin_lock_trylock(volatile int32_t* l) {
  return OSSpinLockTry(l);
}

void _os_nospin_lock_lock(volatile int32_t* l) {
  OSSpinLockLock(l);
}

void _os_nospin_lock_unlock(volatile int32_t* l) {
  OSSpinLockUnlock(l);
}

/* ---- queues ---- */
/* One lock for all queues: OSQueueHead has no room for one, and it is only 4 byte aligned on 32-bit targets, too
   little for a double-word compare-and-swap on ARM. Unlike Apple's queues they are not safe to use in a signal
   handler. */
static volatile int queue_lock;
MRUN_FORK_LOCK(queue_lock, MRUN_RANK_VALUE);

#define LINK(elem, offset) (*(void**)((char*)(elem) + (offset)))

struct queue_head {
  void* first;
  long generation;
};

void OSAtomicEnqueue(struct queue_head* q, void* elem, size_t offset) {
  mrun_lock(&queue_lock);
  LINK(elem, offset) = q->first;
  q->first = elem;
  mrun_unlock(&queue_lock);
}

void* OSAtomicDequeue(struct queue_head* q, size_t offset) {
  mrun_lock(&queue_lock);
  void* elem = q->first;
  if (elem)
    q->first = LINK(elem, offset);
  mrun_unlock(&queue_lock);
  return elem;
}

/* The SDKs declare the FIFO queues for macOS only. */
#if TARGET_OS_OSX
struct fifo_head {
  void* first;
  void* last;
  int unused;
};

void OSAtomicFifoEnqueue(struct fifo_head* q, void* elem, size_t offset) {
  mrun_lock(&queue_lock);
  LINK(elem, offset) = NULL;
  if (q->first)
    LINK(q->last, offset) = elem;
  else
    q->first = elem;
  q->last = elem;
  mrun_unlock(&queue_lock);
}

void* OSAtomicFifoDequeue(struct fifo_head* q, size_t offset) {
  mrun_lock(&queue_lock);
  void* elem = q->first;
  if (elem)
    q->first = LINK(elem, offset);
  mrun_unlock(&queue_lock);
  return elem;
}
#endif
