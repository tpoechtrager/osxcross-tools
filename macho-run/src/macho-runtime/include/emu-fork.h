/* The locks of the C library that fork takes (libc/process/fork.c): only the calling thread exists in the child, so no other
   thread may hold one at that moment. A thread that holds a lock may take one of a higher rank, never one of its own
   or a lower rank. The locks of the malloc zones come right before EMU_RANK_HEAP. The lock of dlopen (dyld/dlfcn.c)
   is not taken: initializers run under it and may wait for the thread that forks. The child resets it. */
#pragma once

struct emu_fork_lock {
  volatile int* lock;
  long rank;
};

enum {
  EMU_RANK_CALLS_OUT = 5, /* holds others while it calls into other parts of the library (getpwuid, localtime) */
  EMU_RANK_OUTER = 10, /* holds others while it allocates or registers functions */
  EMU_RANK_LIST = 20,
  EMU_RANK_VALUE = 30,
  EMU_RANK_ENV = 40,
  EMU_RANK_THREADS = 50,
  EMU_RANK_HEAP = 60
};

#define EMU_FORK_LOCK(name, order)                                                                                     \
  __attribute__((used, section("__DATA,__emu_forklock"))) static struct emu_fork_lock emu_fork_##name = {&name, order}
