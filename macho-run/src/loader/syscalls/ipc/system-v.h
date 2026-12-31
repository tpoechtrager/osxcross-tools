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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_IPC_SYSTEM_V_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_IPC_SYSTEM_V_H

// The calls of System V semaphores, shared memory and message queues
// (Call::SYSV_IPC): the objects are those of the host, so that other processes
// share them, with Darwin's numbers and errno values. The operations and the
// status words are those of
// macho-runtime/include/mrunipc.h.

#include <cstdint>

class AddressSpace;
class Machine;

// Syscalls owns the one object. The callers hold the lock of the loader. A
// semop, msgsnd or msgrcv that has to wait releases it, and with green threads
// it can throw Syscalls::Deferred and start again on a worker. Before the wait
// these calls only read the arguments.
class SystemVIpc {
public:
  SystemVIpc(Machine &machine, AddressSpace &space)
      : machine(machine), space(space) {}

  // The operation 'op' with its arguments at 'block'. Returns the result, or
  // -errno of Darwin.
  int64_t serve(uint64_t op, uint64_t block);

private:
  // The arguments, eight words. a[0] is the id, except for the *get calls
  // (the key) and shmdt (the address).
  typedef uint64_t Args[8];

  Machine &machine;
  AddressSpace &space; // for shmat and shmdt

  // A call of the host that can block: 'call(flags)' returns the result or
  // -errno of Darwin, and leaves errno. Stores what the program gets in 'r'. A
  // signal ends the wait with EINTR, also after a handler with SA_RESTART.
  template <class Call> void blocking(int flags, int64_t &r, Call call);

  // ---- Semaphores ----

  int64_t semGet(const Args &a);
  int64_t semOp(const Args &a);
  int64_t semControl(const Args &a);
  // IPC_STAT, IPC_SET, GETALL and SETALL of semctl.
  int64_t semStatus(const Args &a);

  // ---- Shared memory ----

  int64_t shmGet(const Args &a);
  int64_t shmAttach(const Args &a);
  int64_t shmControl(const Args &a);

  // ---- Message queues ----

  int64_t msgGet(const Args &a);
  int64_t msgSend(const Args &a);
  int64_t msgReceive(const Args &a);
  int64_t msgControl(const Args &a);
};

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_IPC_SYSTEM_V_H
