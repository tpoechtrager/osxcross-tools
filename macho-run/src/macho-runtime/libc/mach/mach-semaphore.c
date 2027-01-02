/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* Mach semaphores (semaphore_create and the rest of <mach/semaphore.h>). A semaphore is a counter, a generation
   number that semaphore_signal_all advances, and a futex word that every change moves, so that waiters of green and
   real threads sleep in mrun_fwait_sig. The port number is an index into a table whose entries are never freed: a
   thread that waits on a destroyed semaphore finds the flag and returns, and no number is used twice. */
#include <mrun-fork.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

typedef unsigned int port_t;

extern int mrun_fwait_sig(volatile void* addr, unsigned val, unsigned long us); /* a signal ends the wait */
extern int mrun_fwake(volatile void* addr, long n);
extern unsigned long mrun_wait_us(unsigned long long ns);
extern int mrun_clock_ns(int id, unsigned long long* ns);
extern port_t mach_task_self_;

#define KERN_OK 0
#define KERN_BAD_ARG 4
#define KERN_ABORT 14
#define KERN_BAD_VALUE 18
#define KERN_TIMED_OUT 49
#define KERN_GONE 37
#define NOTIMEOUT ((unsigned long)-1)

struct msem {
  volatile int lock; /* mrun_lock */
  volatile int seq;  /* the futex word: changes with every signal and destroy */
  int value;
  unsigned gen;      /* semaphore_signal_all */
  int dead;
};

#define PORT_BASE 0x3000u
#define CHUNK 64
#define MAXCHUNKS 1024 /* 65536 semaphores */

static struct msem* volatile chunks[MAXCHUNKS];
static volatile int table_lock;
MRUN_FORK_LOCK(table_lock, MRUN_RANK_OUTER);
static volatile unsigned count; /* changed with table_lock held */

static struct msem* lookup(port_t port) {
  unsigned i = port - PORT_BASE;
  struct msem* c;

  if (port < PORT_BASE || i >= count)
    return 0;

  c = chunks[i / CHUNK];
  return c ? &c[i % CHUNK] : 0;
}

int semaphore_create(port_t task, port_t* sem, int policy, int value) {
  struct msem* s;
  unsigned i;
  (void)policy;

  if (task != mach_task_self_)
    return KERN_BAD_ARG;
  if (value < 0)
    return KERN_BAD_ARG;

  mrun_lock(&table_lock);
  i = count;

  if (i / CHUNK >= MAXCHUNKS) {
    mrun_unlock(&table_lock);
    return KERN_BAD_ARG;
  }

  if (!chunks[i / CHUNK]) {
    struct msem* c = calloc(CHUNK, sizeof *c);

    if (!c) {
      mrun_unlock(&table_lock);
      return KERN_BAD_ARG;
    }

    chunks[i / CHUNK] = c;
  }

  count++;
  mrun_unlock(&table_lock);
  s = &chunks[i / CHUNK][i % CHUNK];
  s->value = value;
  __atomic_thread_fence(__ATOMIC_SEQ_CST);
  *sem = PORT_BASE + i;
  return KERN_OK;
}

/* The waiters return KERN_TERMINATED, and the semaphore is dead for good. */
int semaphore_destroy(port_t task, port_t sem) {
  struct msem* s = lookup(sem);

  if (task != mach_task_self_ || !s)
    return KERN_BAD_ARG;

  mrun_lock(&s->lock);
  s->dead = 1;
  s->seq++;
  mrun_unlock(&s->lock);
  mrun_fwake(&s->seq, -1);
  return KERN_OK;
}

int semaphore_signal(port_t sem) {
  struct msem* s = lookup(sem);

  if (!s)
    return KERN_BAD_ARG;

  mrun_lock(&s->lock);

  if (s->dead) {
    mrun_unlock(&s->lock);
    return KERN_GONE;
  }

  s->value++;
  s->seq++;
  mrun_unlock(&s->lock);
  mrun_fwake(&s->seq, 1);
  return KERN_OK;
}

/* Wakes every thread that waits now. The count does not change. */
int semaphore_signal_all(port_t sem) {
  struct msem* s = lookup(sem);

  if (!s)
    return KERN_BAD_ARG;

  mrun_lock(&s->lock);

  if (s->dead) {
    mrun_unlock(&s->lock);
    return KERN_GONE;
  }

  s->gen++;
  s->seq++;
  mrun_unlock(&s->lock);
  mrun_fwake(&s->seq, -1);
  return KERN_OK;
}

int semaphore_signal_thread(port_t sem, port_t thread) {
  (void)thread;
  return semaphore_signal(sem);
}

/* NS < 0: no timeout. The deadline is on the monotonic clock of mrun_clock_ns, which --fixed-clock stops: then the
   timeout ends the wait at once. */
static int wait_ns(port_t sem, long long ns) {
  struct msem* s = lookup(sem);
  unsigned long long start = 0, now, slept = 0; /* SLEPT: the pieces that timed out, with --fixed-clock */
  unsigned gen;
  int timed = ns >= 0, clock = 0;

  if (!s)
    return KERN_BAD_ARG;

  if (timed)
    clock = mrun_clock_ns(6, &start) == 0;

  mrun_lock(&s->lock);
  gen = s->gen;

  for (;;) {
    int seq;
    unsigned long us = NOTIMEOUT;

    if (s->dead) {
      mrun_unlock(&s->lock);
      return KERN_GONE;
    }

    if (s->value > 0) {
      s->value--;
      mrun_unlock(&s->lock);
      return KERN_OK;
    }

    if (s->gen != gen) {
      mrun_unlock(&s->lock);
      return KERN_OK;
    }

    if (timed) {
      unsigned long long used = slept;

      if (clock && mrun_clock_ns(6, &now) == 0)
        used = now > start ? now - start : 0;

      if (used >= (unsigned long long)ns) {
        mrun_unlock(&s->lock);
        return KERN_TIMED_OUT;
      }

      us = mrun_wait_us((unsigned long long)ns - used);
    }

    seq = s->seq;
    mrun_unlock(&s->lock);
    if (mrun_fwait_sig(&s->seq, (unsigned)seq, us) == 1 && !clock)
      slept += us * 1000ull;
    mrun_lock(&s->lock);
  }
}

int semaphore_wait(port_t sem) {
  return wait_ns(sem, -1);
}

/* A relative time: mach_timespec_t, seconds and nanoseconds. */
struct mts {
  unsigned int tv_sec;
  int tv_nsec;
};

int semaphore_timedwait(port_t sem, struct mts t) {
  if (t.tv_nsec < 0 || t.tv_nsec >= 1000000000)
    return KERN_BAD_VALUE;
  return wait_ns(sem, (long long)t.tv_sec * 1000000000ll + t.tv_nsec);
}

int semaphore_wait_signal(port_t wait, port_t signal) {
  int r = semaphore_signal(signal);

  return r ? r : semaphore_wait(wait);
}

int semaphore_timedwait_signal(port_t wait, port_t signal, struct mts t) {
  int r = semaphore_signal(signal);

  return r ? r : semaphore_timedwait(wait, t);
}
