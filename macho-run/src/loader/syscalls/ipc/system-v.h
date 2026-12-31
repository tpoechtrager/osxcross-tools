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

#include <cstdint>

class AddressSpace;
class Machine;

class SystemVIpc {
public:
  SystemVIpc(Machine &machine, AddressSpace &space)
      : machine(machine), space(space) {}

  // The operation 'op' of mrunipc.h with the arguments in 'block'. Returns the
  // result or -errno.
  int64_t serve(uint64_t op, uint64_t block);

private:
  // the words of the block of arguments
  typedef uint64_t Args[8];

  Machine &machine;
  AddressSpace &space;

  // A blocking call of the host: CALL(FLAGS) returns -errno of Darwin or the
  // result, and leaves errno. A signal ends it with EINTR, also after a handler
  // with SA_RESTART.
  template <class Call> void blocking(int flags, int64_t &r, Call call);
  int64_t semGet(const Args &a);
  // semop(id, sops, nsops)
  int64_t semOp(const Args &a);
  // semctl(id, semnum, cmd, value, array or status)
  int64_t semControl(const Args &a);
  // IPC_STAT, IPC_SET, GETALL and SETALL of semctl
  int64_t semStatus(const Args &a);
  int64_t shmGet(const Args &a);
  int64_t shmAttach(const Args &a);
  int64_t shmControl(const Args &a);
  int64_t msgGet(const Args &a);
  int64_t msgSend(const Args &a);
  int64_t msgReceive(const Args &a);
  int64_t msgControl(const Args &a);
};

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_IPC_SYSTEM_V_H
