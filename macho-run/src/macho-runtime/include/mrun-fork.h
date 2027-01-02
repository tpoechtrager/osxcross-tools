/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The locks of the C library that fork takes (libc/process/fork.c): only the calling thread exists in the child, so no other
   thread may hold one at that moment. A thread that holds a lock may take one of a higher rank, never one of its own
   or a lower rank. The locks of the malloc zones come right before MRUN_RANK_HEAP. The lock of dlopen (dyld/dlfcn.c)
   is not taken: initializers run under it and may wait for the thread that forks. The child resets it. */
#pragma once

struct mrun_fork_lock {
  volatile int* lock;
  long rank;
};

enum {
  MRUN_RANK_CALLS_OUT = 5, /* holds others while it calls into other parts of the library (getpwuid, localtime) */
  MRUN_RANK_OUTER = 10, /* holds others while it allocates or registers functions */
  MRUN_RANK_LIST = 20,
  MRUN_RANK_VALUE = 30,
  MRUN_RANK_ENV = 40,
  MRUN_RANK_THREADS = 50,
  MRUN_RANK_HEAP = 60,
  MRUN_RANK_ATOMIC = 70 /* of __atomic_*, which the force_lock of a malloc zone may call; nothing is called under them */
};

#define MRUN_FORK_LOCK(name, order)                                                                                    \
  __attribute__((used, section("__DATA,__mrun_forklock"))) static struct mrun_fork_lock mrun_fork_##name =             \
      {&name, order}
