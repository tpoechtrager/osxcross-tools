/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* mach_thread_self, which the Clang binaries link with LLVM_ENABLE_THREADS. */
#include <errno.h>
#include <stddef.h>

extern unsigned long mrun_tself(void); /* libc/thread/pthread-stubs.c */

unsigned mach_thread_self(void) {
  return (unsigned)mrun_tself();
}

