/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* Included (-include) into every C file of the C library of the emulator. The functions go into a section of
   their own, which the loader never preempts a green thread in (src/loader/core/scheduler.h). With real
   threads (--native) that guarantee does not exist: the state of the library is protected by locks. */
#pragma clang section text = "__TEXT,__mrunlibc"

/* A lock of the C library: a word of 0 (free), 1 (locked) or 2 (locked, with waiters), as in Drepper's
   "Futexes are tricky". Keep it short and never call user code while it is held (pthread-stubs.c). */
extern void mrun_lock(volatile int* lock);
extern void mrun_unlock(volatile int* lock);
