/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* The interface between the loader, the native helpers and the runtime: the messages on the socket of a helper,
 * the system calls of the runtime and the tables that the loader writes into it. Raise the number by hand with every
 * change after which an older part no longer works with a newer one. */
#ifndef MRUN_INTERFACE_H
#define MRUN_INTERFACE_H

#define MACHO_RUN_INTERFACE 5

/* The native helpers and the runtime hold a struct mrun_interface. The loader finds the one of a helper by the text,
 * in the first 4096 bytes of the file, and the one of a runtime by the symbol mrun_interface. */
#define MACHO_RUN_INTERFACE_TAG "macho-run interface"

/* Real threads on x86_64: mrun_direct(function) gives the address of a function in the image of the helper that the C
 * library calls instead of a system call of the runtime, which costs a SIGSYS. 0 for a number that the helper does not
 * have, and always without real threads and on other CPUs: the system call remains the way that works everywhere. */
#define MRUN_DIRECT_CLOCK 0 /* long f(long kind, long time[2]): clock_gettime of Linux */
#define MRUN_DIRECT_WAKE 1  /* long f(volatile void* address, long n): FUTEX_WAKE of Linux, 0 <= n <= INT_MAX */
#define MRUN_DIRECT_YIELD 2 /* long f(void): sched_yield of Linux */
#define MRUN_DIRECT_PID 3   /* not a function: the address of an int with the process id, for getpid */

#define MRUN_DIRECT_CALL 4  /* the way of the system call stubs to the loader, with a calling convention of its own:
                               native-runner/helper-x86_64.S. Not for calls that end or start a thread or a process. */
#define MRUN_DIRECT_BARRIER 5 /* long f(long command): membarrier of Linux */

/* The end of the main thread's stack (Machine::buildStack). */
#define MRUN_STACK_TOP 0x70000000

struct mrun_interface {
  char tag[sizeof MACHO_RUN_INTERFACE_TAG];
  unsigned int number; /* little endian */
};

#endif
