/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* time and clock.
   tools/split-libc.py cuts one unit per global function out of this file. */
#include "../libc-shared.h"

typedef long time_t_;

extern int mrun_clock_ns(int id, uint64_t* ns);

/* With --fixed-clock both are 0. */
long time(long* t) {
  uint64_t ns = 0;
  long s;

  mrun_clock_ns(0, &ns);
  s = (long)(ns / 1000000000u);
  if (t)
    *t = s;
  return s;
}

/* The CPU time of the process in microseconds (CLOCKS_PER_SEC is 1000000). */
long clock(void) {
  uint64_t ns = 0;

  mrun_clock_ns(12, &ns);
  return (long)(ns / 1000);
}
