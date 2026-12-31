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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_IPC_SEMAPHORES_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_IPC_SEMAPHORES_H

// POSIX named semaphores: Call::SEM_OPEN and Call::SEM (semaphores.cpp).

#include <cstdint>
#include <vector>

class Machine;
class Syscalls;

// The semaphores that the program has open. Syscalls owns the one object. The
// callers hold the lock of the loader. sem_wait releases it while it waits, and
// with green threads it can throw Syscalls::Deferred and start again on a
// worker; before that it only looks at the semaphore with sem_trywait.
class NamedSemaphores {
public:
  NamedSemaphores(Machine &machine, Syscalls &calls)
      : machine(machine), calls(calls) {}

  // sem_open(name, oflag, mode, value): the number of the semaphore, or -errno
  // of Darwin.
  int64_t open(uint64_t name, uint64_t oflag, uint64_t mode, uint64_t value);
  // The other calls: 'op' on the semaphore number 'arg' (sem_unlink: 'arg' is
  // the name). Returns 0 or -errno of Darwin.
  int64_t serve(uint64_t op, uint64_t arg);

private:
  Machine &machine;
  Syscalls &calls;
  // the host's sem_t of the program's semaphores, by number (null: closed)
  std::vector<void *> sems;
};

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_IPC_SEMAPHORES_H
