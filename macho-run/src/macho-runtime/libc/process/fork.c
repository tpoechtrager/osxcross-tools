/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* fork: the loader copies the process with the calling thread only. As in Darwin's libSystem, the thread takes the locks
   of the C library and of the malloc zones before the fork, and both processes release them. */
#include <mrun-fork.h>
#include <mrun-old-sdk.h>
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <unistd.h>

extern int mrun_fork(void);
extern void mrun_mach_after_fork(void);    /* mach-ipc.c */
extern void mrun_stdio_after_fork(void);   /* stdio.c */
extern void mrun_threads_after_fork(void); /* pthread-stubs.c */
extern void mrun_heap_fork(void);          /* malloc.c */
extern void mrun_heap_after_fork(int child);
extern void mrun_random_after_fork(void);  /* arc4random.c */
__attribute__((weak)) void mrun_zones_lock(int on) { (void)on; } /* malloc-zone.c */
__attribute__((weak)) void mrun_zones_after_fork(void) {}      /* malloc-zone.c */
__attribute__((weak)) void mrun_dyld_after_fork(void) {}       /* dlfcn.c */
__attribute__((weak)) void mrun_clock_after_fork(void) {}      /* mach-clock.c */

/* pthread_atfork: PREPARE in the reverse order of registration before the fork, PARENT and CHILD in the order of
   registration after it. */
#define MAX_ATFORK 64
static void (*atfork[MAX_ATFORK][3])(void);
static int n_atfork;
static volatile int atfork_lock; /* n_atfork and the next free entry; entries below n_atfork do not change */
MRUN_FORK_LOCK(atfork_lock, MRUN_RANK_OUTER);

int pthread_atfork(void (*prepare)(void), void (*parent)(void), void (*child)(void)) {
  int r = ENOMEM;

  mrun_lock(&atfork_lock);
  if (n_atfork != MAX_ATFORK) {
    atfork[n_atfork][0] = prepare;
    atfork[n_atfork][1] = parent;
    atfork[n_atfork][2] = child;
    n_atfork++;
    r = 0;
  }
  mrun_unlock(&atfork_lock);
  return r;
}

extern struct mrun_fork_lock locks_start[] __asm("section$start$__DATA$__mrun_forklock");
extern struct mrun_fork_lock locks_end[] __asm("section$end$__DATA$__mrun_forklock");

static void library_locks(int on) {
  long rank = 0;
  int zones = 0;

  for (;;) { /* one rank after the other */
    long next = 0;

    for (struct mrun_fork_lock* l = locks_start; l < locks_end; l++) {
      if (l->rank > rank && (!next || l->rank < next))
        next = l->rank;
    }

    if (!next)
      break;
    rank = next;

    /* The holders of the locks before the heap allocate, which a zone of the program may do with a lock of its
       own. */
    if (on && !zones && rank >= MRUN_RANK_HEAP) {
      mrun_zones_lock(1);
      zones = 1;
    }

    for (struct mrun_fork_lock* l = locks_start; l < locks_end; l++) {
      if (l->rank != rank)
        continue;
      if (on)
        mrun_lock(l->lock);
      else
        mrun_unlock(l->lock);
    }
  }

  if (!on)
    mrun_zones_lock(0);
  else if (!zones)
    mrun_zones_lock(1);
}

static pid_t copy_process(void) {
  library_locks(1);
  mrun_heap_fork();

  int r = mrun_fork();

  if (r == 0)
    mrun_random_after_fork();
  mrun_heap_after_fork(r == 0);
  if (r == 0) {
    mrun_threads_after_fork(); /* before a lock wakes a waiter of the parent */
    mrun_dyld_after_fork();
    mrun_zones_after_fork();
  }
  library_locks(0);

  if (r == 0) {
    mrun_stdio_after_fork();
    mrun_mach_after_fork();
    mrun_clock_after_fork(); /* its ports went with those of the parent */
  }

  if (r < 0) {
    errno = -r;
    return -1;
  }

  return r;
}

pid_t fork(void) {
  /* The handlers run without the lock, as they may register more. Those come too late for this fork. */
  mrun_lock(&atfork_lock);
  int n = n_atfork;
  mrun_unlock(&atfork_lock);

  for (int i = n - 1; i >= 0; i--)
    if (atfork[i][0])
      atfork[i][0]();

  pid_t pid = copy_process();
  int e = errno;

  for (int i = 0; i < n; i++)
    if (atfork[i][pid ? 1 : 2])
      atfork[i][pid ? 1 : 2]();

  errno = e;
  return pid;
}

/* The end of vfork (macho-runtime/syscalls) when the loader returned the error R. ENOTSUP: the child cannot share the
   memory with the parent here, so it gets a copy, and the parent goes on at once. */
int mrun_vfork_failed(int r) {
  if (r == -ENOTSUP)
    return copy_process();
  errno = -r;
  return -1;
}
