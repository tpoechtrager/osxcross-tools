/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* thread_policy_set and thread_policy_get. The policies are hints about scheduling, which the host does: they are
   kept per thread and read back as on macOS 26, and change nothing else. */
#include <mrun-fork.h>
#include <stdint.h>
#include <stdlib.h>

extern int mrun_thread_runs(unsigned id);
extern unsigned mrun_thread_starts(unsigned id);

#define KERN_SUCCESS 0
#define KERN_INVALID_ARGUMENT 4
#define MACH_SEND_INVALID_DEST 0x10000003

enum { EXTENDED = 1, TIME_CONSTRAINT = 2, PRECEDENCE = 3, AFFINITY = 4, LATENCY_QOS = 7, THROUGHPUT_QOS = 8 };

struct policies {
  struct policies* next;
  unsigned thread, starts;
  int realtime; /* a time constraint is set */
  int timeshare, precedence, affinity, latency, throughput;
  int constraint[4]; /* period, computation, constraint, preemptible */
};

static struct policies* list;
static volatile int lock;
MRUN_FORK_LOCK(lock, MRUN_RANK_OUTER);

/* The number of integers of a flavor, 0 for an unknown one. */
static unsigned words(int flavor) {
  switch (flavor) {
    case TIME_CONSTRAINT:
      return 4;
    case EXTENDED:
    case PRECEDENCE:
    case AFFINITY:
    case LATENCY_QOS:
    case THROUGHPUT_QOS:
      return 1;
  }

  return 0;
}

static void defaults(struct policies* p) {
  /* 5 ms of computation within 10 ms, in ticks of mach_absolute_time */
#ifdef __aarch64__
  int ms = 24000;
#else
  int ms = 1000000;
#endif
  p->realtime = 0;
  p->timeshare = 1;
  p->precedence = p->affinity = p->latency = p->throughput = 0;
  p->constraint[0] = 0;
  p->constraint[1] = 5 * ms;
  p->constraint[2] = 10 * ms;
  p->constraint[3] = 1;
}

/* The entry of THREAD, made with the defaults; NULL without memory. Called with the lock held. */
static struct policies* find(unsigned thread) {
  unsigned starts = mrun_thread_starts(thread);
  struct policies* p;

  for (p = list; p && p->thread != thread; p = p->next)
    ;

  if (!p) {
    p = malloc(sizeof *p);

    if (!p)
      return 0;

    p->thread = thread;
    p->starts = starts - 1;
    p->next = list;
    list = p;
  }

  /* A new thread with the number of an ended one starts with the defaults. */
  if (p->starts != starts) {
    p->starts = starts;
    defaults(p);
  }

  return p;
}

static int* field(struct policies* p, int flavor) {
  switch (flavor) {
    case EXTENDED:
      return &p->timeshare;
    case TIME_CONSTRAINT:
      return p->constraint;
    case PRECEDENCE:
      return &p->precedence;
    case AFFINITY:
      return &p->affinity;
    case LATENCY_QOS:
      return &p->latency;
    default:
      return &p->throughput;
  }
}

int thread_policy_set(unsigned thread, int flavor, int* info, unsigned count) {
  unsigned n = words(flavor);
  struct policies* p;
  int result = KERN_SUCCESS;

  if (!mrun_thread_runs(thread))
    return MACH_SEND_INVALID_DEST;

  if (!n || count < n)
    return KERN_INVALID_ARGUMENT;

  mrun_lock(&lock);
  p = find(thread);

  if (!p) {
    result = 6; /* KERN_RESOURCE_SHORTAGE */
  } else {
    int* f = field(p, flavor);

    for (unsigned i = 0; i < n; i++)
      f[i] = info[i];

    /* Extended and time constraint policy replace each other. */
    if (flavor == TIME_CONSTRAINT)
      p->realtime = 1;
    else if (flavor == EXTENDED)
      p->realtime = 0;
  }

  mrun_unlock(&lock);
  return result;
}

int thread_policy_get(unsigned thread, int flavor, int* info, unsigned* count, int* get_default) {
  unsigned n = words(flavor);
  struct policies d, *p;

  if (!mrun_thread_runs(thread))
    return MACH_SEND_INVALID_DEST;

  if (!n || *count < n)
    return KERN_INVALID_ARGUMENT;

  mrun_lock(&lock);
  p = find(thread);

  if (!p || *get_default || (flavor == TIME_CONSTRAINT && !p->realtime) || (flavor == EXTENDED && p->realtime)) {
    defaults(&d);
    p = &d;
    *get_default = 1;
  }

  int* f = field(p, flavor);

  for (unsigned i = 0; i < n; i++)
    info[i] = f[i];

  mrun_unlock(&lock);
  return KERN_SUCCESS;
}
