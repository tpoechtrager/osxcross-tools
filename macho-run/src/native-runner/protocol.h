/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-or-later                          *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  as published by the Free Software Foundation; either version 2     *
 *  or (at your option) any later version; see macho-run/COPYING.      *
 ***********************************************************************/

#ifndef OSXCROSS_MACHO_RUN_NATIVE_RUNNER_PROTOCOL_H
#define OSXCROSS_MACHO_RUN_NATIVE_RUNNER_PROTOCOL_H

/* The messages between the loader (src/loader/cpu/native/) and the helper, and
 * the numbers of the memory that both share. Included by C (the helper) and
 * C++ (the loader). The calls of x86_64 that do without messages are in
 * direct-call.h.
 *
 * The socket is SOCK_SEQPACKET. With real threads every thread has one of its
 * own.
 *
 * Loader to helper: u64 nops, u64 run, u64 sequence number, register block,
 * then 'nops' operations of u64 kind (MappingOp), address, size, protection.
 * Descriptors travel with SCM_RIGHTS, in the order of the operations that take
 * one. run = 1 ends the message series: continue the program with this register
 * block. A sequence number other than 0 orders the operations of the threads:
 * the helper applies them in the order of the numbers.
 *
 * Helper to loader: the register block (system call number in the slot of the
 * architecture), then a u64 kind (TrapKind), four u64 and the u64 thread id of
 * the sending thread in the host.
 *
 * The register block has one slot for each register. An arm64_32 program has
 * the slots of aarch64, 64 bits each, although its words have 32:
 *
 *   ARM (32-bit slots)      r0-r12, sp, lr, pc, cpsr, -
 *   aarch64 (64-bit slots)  x0-x30, sp, pc, pstate
 *   x86_64 (64-bit slots)   rax, rdi, rsi, rdx, r10, r8, r9, rsp, rcx, r11,
 *                           rip, rbx, rbp, r12-r15, rflags
 *   i386 (32-bit slots)     eax, ecx, edx, ebx, esi, edi, ebp, esp, eip, eflags
 */

#include <stdint.h>

#ifdef __cplusplus
namespace native {
/* the underlying type of the enumerations, which C does not let one choose */
#define MRUN_U64 : uint64_t
#define MRUN_SHARED_VOLATILE
#else
#define MRUN_U64
#define MRUN_SHARED_VOLATILE volatile
#endif

/* The operations of a message of the loader. */
enum MappingOp MRUN_U64 {
  /* Map shared (MAP_SHARED_PAGES) or privately (MAP_PRIVATE_PAGES) the next
   * descriptor of the message. The low byte of the protection is the
   * protection, the rest is the file offset in 4 KB pages. */
  MAP_SHARED_PAGES = 0,
  PROTECT = 1,
  UNMAP = 2,
  MAP_PRIVATE_PAGES = 3,
  /* Save the context of the interrupted thread into slot 'address', load the
   * context of slot 'address' into it. */
  CTX_SAVE = 4,
  CTX_RESTORE = 5,
  SET_SLICE = 6, /* the time slice in microseconds ('address'; 0: none) */
  /* Real threads: start a thread. The next descriptor is the thread's own
   * channel, address = pc, size = sp. SPAWN_ARGS follows: address and size
   * are the first and second argument of that thread, and the protection is
   * the number of its record in the shared table. */
  SPAWN = 7,
  SPAWN_ARGS = 8,
  /* Real threads from now on. The low byte of 'address' is the size of a word
   * of the program, the rest is the number of the record of the receiving
   * thread. Size and protection are start and size of the C library. The next
   * descriptor is the shared table. */
  REAL_THREADS = 9,
  /* The process takes the name of the program (PR_SET_NAME). Address, size and
   * protection have room for 24 bytes of it; the loader sends at most 15
   * characters. */
  SET_NAME = 10,
  /* arm64_32: the program takes 32-bit addresses, and the helper continues a
   * branch to an address above 4 GB at its lower half. */
  ADDR32 = 11,
  /* shmat of a segment at 'address'. The low 8 bits of the protection are the
   * protection, the segment id is in the bits above. */
  MAP_SHM = 12,
  /* The next descriptor is the lifeline of the child that the next FORK
   * starts. */
  FORK_LIFE = 13,
  /* Fork this process. The next descriptor is the channel of the child (see
   * fork_child). The helper answers with TRAP_FORKED. The last operation of
   * its message. */
  FORK = 14,
  SET_GROUP = 15, /* address: the process group, 0 for a new session */
  /* arm64e: switch the keys of pointer authentication of the thread off (new
   * threads inherit that); ends the helper if it cannot. */
  PTRAUTH_OFF = 16,
  /* aarch64: instructions in the text at address, size may be replaced
   * (patch-aarch64.h), with stubs in the free area whose address is in the
   * protection: its low 12 bits are the size in units of 64 KB. */
  PATCH_TEXT = 17,
  /* aarch64: the next descriptor is the memory for the counters of that
   * (InsnCounters). */
  INSN_COUNTS = 18,
  /* The pages at address, size show the shared file mapping that the page
   * before them has (see showFileAgain). */
  FILE_AGAIN = 19,
  /* Answer with TRAP_APPLIED when everything up to here is applied. */
  CONFIRM = 20,
};

/* The kind of a message of the helper. */
enum TrapKind MRUN_U64 {
  TRAP_SYSCALL = 0,
  /* the time slice ended, or the loader interrupted the program with
   * SIGALRM */
  TRAP_SLICE_END = 1,
  TRAP_THREAD_EXIT = 2, /* the thread ends */
  /* A fault of the program: the four u64 are the Linux signal, si_code,
   * si_addr and the access (1 read, 2 write, 3 instruction fetch, 0 not
   * known). */
  TRAP_FAULT = 3,
  /* The thread returns from a futex wait of its own and the loader wants it
   * stopped (Shared::stop). */
  TRAP_STOP = 4,
  /* The answer to FORK: the first of the four u64 is the pid of the child or
   * a negative errno. */
  TRAP_FORKED = 5,
  TRAP_APPLIED = 6, /* the answer to CONFIRM */
};

enum {
  MAX_OPS = 128,        /* operations in one message */
  CONTEXT_SLOTS = 4112, /* saved contexts of CTX_SAVE */
  SHARED_COUNT = 8192,  /* records in the shared table */
  SHARED_SIZE = 512     /* bytes of each */
};

/* The start of the record of a thread in the shared table. The registers of the
 * program follow it (while 'waiting' is set). The thread sets 'waiting' before
 * it sleeps in a futex wait and clears it after, then looks at 'stop'. The
 * loader sets 'stop' and then looks at 'waiting'. The accesses are sequentially
 * consistent: a thread that the loader sees waiting sees 'stop' after its wait.
 * A thread that the loader sees not waiting may have looked at 'stop' before it
 * was set, so the loader repeats SIGALRM until it stops (waitStopped). */
struct Shared {
  /* the thread has to ask the loader after a futex wait */
  MRUN_SHARED_VOLATILE uint32_t stop;
  /* the thread is in a futex wait, and the block holds its registers */
  MRUN_SHARED_VOLATILE uint32_t waiting;
  /* the thread in the host, 0 until it runs */
  MRUN_SHARED_VOLATILE uint32_t tid;
  /* A signal waits until the thread leaves the C library; 0: none waits. While
   * this is the number of the last signal, SIGALRM has no effect inside the
   * library, unless 'stop' is set or the program is right behind a wait (see
   * on_alarm). */
  MRUN_SHARED_VOLATILE uint32_t held;
  /* The signal mask of the program. On x86_64 with real threads mrun_set_tp
   * returns its address, and setjmp and longjmp read it there. */
  MRUN_SHARED_VOLATILE uint32_t mask;
  uint32_t unused;
};

#ifdef __cplusplus
} // namespace native
#endif

#endif // OSXCROSS_MACHO_RUN_NATIVE_RUNNER_PROTOCOL_H
