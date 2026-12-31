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

// fork and vfork. The child of a vfork that shares the memory of the parent has
// its own Syscalls, but the parent has the address ranges that mmap and the
// like give out: the calls that change them run there (cpu/native/vfork.cpp).
#include "core/machine.h"
#include "core/scheduler.h"
#include "debugger/gdb-stub.h"
#include "guest/darwin-errors.h"
#include "syscalls/syscalls.h"
#include <cerrno>

#include "../../macho-runtime/include/mrunipc.h"

void Syscalls::sysFork(bool share) {
  prepareChildTimes();
  Starting call(*this);
  auto hostFork = [&] { return machine.signals().fork(); };
  pid_t pid;

  if (share) {
    space.share(1);
    pid = machine.cpu().vforkProcess(hostFork);
    int e = errno;

    if (pid != 0)
      space.share(-1);

    errno = e;
  } else {
    pid = machine.cpu().forkProcess(hostFork);
  }

  if (pid == 0) {
    space.endSharing();
    machine.scheduler().forkChild();
    machine.armWatchdog();
    children.clear();
    earlyReaped.clear();
    starting = 1; // this call
    childWaits = 0;
    childless = false;
    childUserUs = childSystemUs = 0;
    kqueues.forkChild();

    if (machine.gdb)
      machine.gdb->forked();
  } else if (pid > 0) {
    childStarted(pid);
  }

  machine.setRet(pid < 0 ? -processError(errno) : pid);
}

// In the child of a vfork: true when the parent has run the call NUM.
bool Syscalls::parentRuns(uint64_t num) {
  int fd = -1;

  switch (num) {
  case guest::Call::MMAP_BLOCK: { // addr, len, prot, flags, fd, offset
    int64_t b[6];
    const int64_t anonymous = 0x1000;

    if (machine.mem().read(machine.reg(Reg::ARG0), b, sizeof b) &&
        !(b[3] & anonymous) && descriptors.mayBeUsed(b[4])) {
      fd = (int)b[4];
    }

    break;
  }

  case guest::Call::SYSV_IPC:
    if (machine.reg(Reg::ARG0) != IPC_MRUN_SHMAT &&
        machine.reg(Reg::ARG0) != IPC_MRUN_SHMDT) {
      return false;
    }

    break;

  case guest::Call::MMAP:
  case guest::Call::MMAP_LOW:
  case guest::Call::MUNMAP:
  case guest::Call::MPROTECT:
  case guest::Call::MADVISE:
  case guest::Call::MSYNC:
  case guest::Call::DISCARD:
  case guest::Call::VM_ALLOCATE:
  case guest::Call::VM_DEALLOCATE:
  case guest::Call::VM_REMAP:
    break;

  default:
    return false;
  }

  machine.cpu().parentCall(fd);
  return true;
}

void Syscalls::callOfChild(int fd) {
  struct Reset {
    ~Reset() { space.useChildFile(AddressSpace::NoChildFile); }

    AddressSpace &space;
  } reset = {space};

  space.useChildFile(fd);
  dispatchCall();
}

std::vector<uint64_t> Syscalls::saveRanges() const { return space.save(); }

void Syscalls::loadRanges(const std::vector<uint64_t> &words) {
  space.load(words);
}
