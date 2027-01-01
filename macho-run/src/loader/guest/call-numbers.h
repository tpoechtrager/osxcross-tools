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

#ifndef OSXCROSS_MACHO_RUN_GUEST_CALL_NUMBERS_H
#define OSXCROSS_MACHO_RUN_GUEST_CALL_NUMBERS_H

#include <cstdint>

// The numbers of the system calls that a program makes. What a call takes and
// returns is described where it is handled.
//
// Keep these numbers in sync with macho-runtime/syscalls/*.S. The low
// numbers follow Darwin. Calls from 0x1000 on are private to the runtime.
// Use 64 bits so an unknown register value cannot alias a valid request.
namespace guest {
enum Call : uint64_t {
  EXIT = 1,
  READ = 3,
  WRITE = 4,
  OPEN = 5,
  CLOSE = 6,
  UNLINK = 10,
  GET_PID = 20,
  KILL = 37,
  GET_PPID = 39,
  // signals (signals/signal-calls.cpp): Darwin's numbers, the arguments of the
  // runtime
  SIG_ACTION = 46,
  SIG_PROC_MASK = 48,
  SIG_PENDING = 52,
  SIG_ALT_STACK = 53,
  SET_ITIMER = 83,
  GET_ITIMER = 86,
  SIG_SUSPEND = 111,
  SIG_RETURN = 184,
  READV = 120,
  WRITEV = 121,
  PTHREAD_KILL = 328,
  PTHREAD_SIG_MASK = 329,
  MSYNC = 65,
  MUNMAP = 73,
  MPROTECT = 74,
  MADVISE = 75,
  MINCORE = 78,
  MMAP = 197, // anonymous only: the mmap of older runtimes
  SEEK = 199,
  MLOCK = 203,
  MUNLOCK = 204,
  MINHERIT = 250,
  ABORT = 0x1000,
  VM_ALLOCATE = 0x1001,
  VM_DEALLOCATE = 0x1002,
  VM_REMAP = 0x1003,
  FILE_INFO = 0x1004,
  FILE_OP = 0x1005,
  OPEN_WITH_ERRNO = 0x1006,
  SPAWN = 0x1007,
  WAIT = 0x1008,
  FORK = 0x1009,
  VFORK = 0x11f0, // -ENOTSUP: the runtime copies the process with FORK
  EXECVE = 0x100a,
  LEGACY_SPAWN = 0x100b,
  EXECV = 0x100c,
  DUP2 = 0x100d,
  ENTROPY = 0x100e, // mrun_entropy(buf, n <= 256): random bytes of the host
  PIPE = 0x100f,
  THREAD_CREATE = 0x1010,
  THREAD_WAIT = 0x1011,
  THREAD_WAKE = 0x1012,
  THREAD_YIELD = 0x1013,
  THREAD_EXIT = 0x1014,
  MMAP_LOW = 0x1015,
  CLOCK = 0x1016,
  HOST_INFO = 0x1017,
  // mrun_direct(function): the helper answers it with real threads, 0 here
  DIRECT = 0x1020,
  TERMINAL_INFO = 0x1018,
  NET = 0x1019,
  PROCESS = 0x1030, // ids, limits, rusage (syscalls/process/)
  // dlopen and friends (macho/dlfcn.cpp, syscalls/system/dyld.cpp)
  DYLD = 0x1031,
  // mmap with its six arguments in a block (the sixth is on the stack on 32-bit
  // ARM)
  MMAP_BLOCK = 0x1040,
  CACHE_FLUSH = 0x1041, // sys_icache_invalidate(addr, len)
  // mrun_discard(addr, len): free pages of the heap, they read zeros afterwards
  DISCARD = 0x1110,
  // mrun_sem_open(name, oflag, mode, value): POSIX named semaphores
  // (syscalls/ipc/semaphores.cpp)
  SEM_OPEN = 0x1111,
  SEM = 0x1112, // mrun_sem(op, number or name)
  // suspend, resume and registers of another thread (mach.c: thread_suspend and
  // others)
  THREAD_CONTROL = 0x1190,
  // extended attributes and pseudo terminals (syscalls/extras.cpp)
  EXTRAS = 0x1160,
  // System V semaphores, shared memory and message queues
  // (syscalls/ipc/system-v.cpp)
  SYSV_IPC = 0x1130,
  SYS_INFO = 0x1090, // sysctl and Mach host queries (syscalls/system/)
  // sigwait(set): a pending signal of SET, 0 for none yet
  // (signals/waiting.cpp)
  SIG_WAIT = 0x1120,
  // mrun_set_tp(base, slot): i386 and x86_64, the base of %gs of the calling
  // thread
  THREAD_POINTER = 0x1070,
  KQUEUE = 0x1150, // kqueue and kevent (syscalls/events/)
  // mrun_fwait_sig: as FutexWait, and 3 when a signal of the program ended the
  // wait
  THREAD_WAIT_SIGNAL = 0x1100,
  // the mappings for mach_vm_region and the address limits of task_info
  // (syscalls/memory/memory-calls.cpp)
  VM_QUERY = 0x10a0,
  // the directory of the run for Mach IPC between processes
  // (syscalls/system/mach-session.cpp)
  MACH_SESSION = 0x1180,
  // mrun_renamex(block): renameatx_np (syscalls/files/rename.cpp)
  RENAME_FLAGS = 0x1200,
};

} // namespace guest

#endif // OSXCROSS_MACHO_RUN_GUEST_CALL_NUMBERS_H
