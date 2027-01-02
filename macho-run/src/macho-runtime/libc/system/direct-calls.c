/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* See include/mrun-direct.h. */
#include <mrun-direct.h>
#include <mrun-interface.h>

#ifdef __x86_64__
extern void* mrun_direct(long function);
extern void mrun_tyield_raw(void);
extern int mrun_getpid(void);
extern void mrun_heap_main(void); /* libc/thread/pthread-stubs.c */

long (*mrun_direct_clock)(long, long[2]);
long (*mrun_direct_wake)(volatile void*, long);
long (*mrun_direct_yield)(void);
long (*mrun_direct_barrier)(long);
const volatile int* mrun_direct_pid;
void* mrun_direct_call;

void mrun_direct_init(void) {
  mrun_direct_clock = (long (*)(long, long[2]))mrun_direct(MRUN_DIRECT_CLOCK);
  mrun_direct_wake = (long (*)(volatile void*, long))mrun_direct(MRUN_DIRECT_WAKE);
  mrun_direct_yield = (long (*)(void))mrun_direct(MRUN_DIRECT_YIELD);
  mrun_direct_barrier = (long (*)(long))mrun_direct(MRUN_DIRECT_BARRIER);
  mrun_direct_pid = mrun_direct(MRUN_DIRECT_PID);
  mrun_direct_call = mrun_direct(MRUN_DIRECT_CALL);
  mrun_heap_main();
}

/* The loader sets the value for each process, before the child of fork or vfork runs. */
int getpid(void) {
  return mrun_direct_pid ? *mrun_direct_pid : mrun_getpid();
}

void mrun_tyield(void) {
  if (mrun_direct_yield)
    mrun_direct_yield();
  else
    mrun_tyield_raw();
}
#endif
