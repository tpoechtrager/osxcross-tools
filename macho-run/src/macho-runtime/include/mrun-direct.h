/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The functions of the native helper that replace system calls of the runtime (mrun_direct, mrun-interface.h). The
   pointers are 0 where the helper has none: the caller makes the system call then. Startup sets them while there is one
   thread, so they need no synchronization. */
#ifndef MRUN_DIRECT_H
#define MRUN_DIRECT_H

#ifdef __x86_64__
extern long (*mrun_direct_clock)(long kind, long time[2]);
extern long (*mrun_direct_wake)(volatile void* addr, long n);
extern long (*mrun_direct_yield)(void);
extern long (*mrun_direct_barrier)(long command);
extern const volatile int* mrun_direct_pid;
extern void* mrun_direct_call; /* only for the stubs in sys-x86_64.S */
#endif

#endif
