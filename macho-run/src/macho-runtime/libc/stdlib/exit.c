/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* atexit and the ends of a program.
   tools/split-libc.py cuts one unit per global function out of this file. */
#include "../libc-shared.h"

int atexit(void (*f)(void)) {
  int r = -1;

  mrun_lock(&atexit_lock);
  if (atexit_n != MAXATEXIT) {
    atexit_fn[atexit_n++] = f;
    r = 0;
  }
  mrun_unlock(&atexit_lock);
  return r;
}

/* The atexit functions in LO..HI, for dlclose (mrun_finalize_range in cxa-atexit.h), the last one first. */
void mrun_atexit_finalize_range(uintptr_t lo, uintptr_t hi) {
  for (;;) {
    void (*f)(void) = 0;

    mrun_lock(&atexit_lock);
    for (int i = atexit_n; i > 0; i--)
      if (MRUN_FUNCTION_ADDRESS(atexit_fn[i - 1]) >= lo && MRUN_FUNCTION_ADDRESS(atexit_fn[i - 1]) < hi) {
        f = atexit_fn[i - 1];
        memmove(atexit_fn + i - 1, atexit_fn + i, (atexit_n - i) * sizeof *atexit_fn);
        atexit_n--;
        break;
      }
    mrun_unlock(&atexit_lock);
    if (!f)
      break;
    f();
  }
}

void exit(int status) {
  mrun_tlv_run_dtors();
  for (;;) { /* a handler may register more; none runs under the lock */
    void (*f)(void);

    mrun_lock(&atexit_lock);
    f = atexit_n ? atexit_fn[--atexit_n] : 0;
    mrun_unlock(&atexit_lock);
    if (!f)
      break;
    f();
  }

  mrun_stdio_exit();
  _exit(status);
}

void _exit(int status) {
  __armv7run_exit(status);
}

/* Darwin's abort flushes the open streams first (glibc does not). */
void abort(void) {
  mrun_stdio_exit();
  mrun_abort_signal();
  __armv7run_abort();
}
