/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The clocks and the number of CPUs that the loader reports (src/loader/syscalls/system/clock.cpp). With --native and
   real threads the helper answers mrun_clock itself, so a reading costs no round trip to the loader. */
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "mrun-direct.h"
#include "mrun-sysinfo.h"


extern uint64_t mrun_clock(long kind);    /* 0 real time, 1 monotonic, 2 process CPU time, 3 thread CPU time */
extern long mrun_host_info(long what);    /* 0 number of CPUs, 1 --fixed-clock */

/* --fixed-clock: the clocks stand still, as they did before the loader had real ones. The callers keep their own
   code for it. Known after the first call; two threads that ask at once get the same answer. */
int mrun_fixed_clock(void) {
  static volatile int fixed = -1;
  int f = fixed;

  if (f < 0) {
    f = mrun_host_info(1) != 0;
    fixed = f;
  }

  return f;
}

/* The time of the clock ID of Darwin's <time.h> in nanoseconds. Returns 0 on success, 1 with --fixed-clock and -1
   for another clock (errno is EINVAL). The tick of every clock is a nanosecond (mach_absolute_time has the tick of mach_timebase_info). */
int mrun_clock_ns(int id, uint64_t* ns) {
  long kind;

  if (mrun_fixed_clock())
    return 1;

  switch (id) {
    case 0: /* CLOCK_REALTIME */
      kind = 0;
      break;
    case 4:  /* CLOCK_MONOTONIC_RAW */
    case 5:  /* CLOCK_MONOTONIC_RAW_APPROX */
    case 6:  /* CLOCK_MONOTONIC */
    case 8:  /* CLOCK_UPTIME_RAW */
    case 9:  /* CLOCK_UPTIME_RAW_APPROX */
      kind = 1;
      break;
    case 12: /* CLOCK_PROCESS_CPUTIME_ID */
      kind = 2;
      break;
    case 16: /* CLOCK_THREAD_CPUTIME_ID */
      kind = 3;
      break;
    default:
      errno = EINVAL;
      return -1;
  }

#ifdef __x86_64__
  long time[2];

  if (mrun_direct_clock && mrun_direct_clock(kind, time) == 0) {
    *ns = (uint64_t)time[0] * 1000000000u + (uint64_t)time[1];
    return 0;
  }
#endif
  *ns = mrun_clock(kind);
  return 0;
}

/* NS nanoseconds as the microseconds of mrun_fwait, rounded up, but at most about 35 minutes, which every word holds:
   the caller waits again until its deadline. */
unsigned long mrun_wait_us(uint64_t ns) {
  uint64_t us = ns / 1000 + (ns % 1000 != 0);

  return us > 0x7ffffff0u ? 0x7ffffff0u : (unsigned long)us;
}

/* The CPUs that the program may use: more than one only with --native and real threads. */
int mrun_cpu_count(void) {
  static volatile int cpus;
  int n = cpus;

  if (!n) {
    long c = mrun_host_info(0);

    n = c > 0 ? (int)c : 1;
    cpus = n;
  }

  return n;
}

/* What the host reports about itself (mrun-sysinfo.h), for sysctl and the host calls of Mach. A host that does not
   answer leaves the defaults below: one CPU and 1 GB of memory. */
extern long mrun_sysinfo(long what, void* buf, unsigned long size, long arg);

int mrun_host_snapshot(struct mrun_sysinfo_host* h) {
  long r = mrun_sysinfo(MRUN_SYSINFO_HOST, h, sizeof *h, 0);

  if (r == (long)sizeof *h)
    return 0;

  memset(h, 0, sizeof *h);
  h->size = sizeof *h;
  h->ncpu = h->host_ncpu = h->physical = 1;
  h->memsize = 1ull << 30;
  h->cacheline = 64;
  h->nperflevels = 1;
  h->perf[0].logical = h->perf[0].physical = 1;
  strcpy(h->perf[0].name, "Performance");
  strcpy(h->hostname, "localhost");
  return -1;
}
