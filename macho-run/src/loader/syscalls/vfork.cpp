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

// MORE children of vfork use the memory of this process. Such a child takes
// over a change of the mappings at its next system call or fault. Until then it
// would still reach the old memory at an address that has been unmapped and
// given out again, so released addresses are not reused in that time.
void Syscalls::shareMemory(int more) {
  const bool before = sharing != 0;
  sharing += more;

  if (before != (sharing != 0)) {
    lowMap.hold(sharing != 0);
    highMap.hold(sharing != 0);
    vmFloor = 0;
  }
}

void Syscalls::sysFork(bool share) {
  prepareChildTimes();
  Starting call(*this);
  auto hostFork = [&] { return machine.signals().fork(); };
  pid_t pid;

  if (share) {
    shareMemory(1);
    pid = machine.cpu().vforkProcess(hostFork);
    int e = errno;

    if (pid != 0)
      shareMemory(-1);

    errno = e;
  } else {
    pid = machine.cpu().forkProcess(hostFork);
  }

  if (pid == 0) {
    shareMemory(-sharing);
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
    ~Reset() { file = NoChildFile; }

    int &file;
  } reset = {childFile};

  childFile = fd;
  dispatchCall();
}

// Every container as its number of words and the words.
std::vector<uint64_t> Syscalls::saveRanges() const {
  std::vector<uint64_t> out = {mapsReady};

  for (const AddrRanges *r : {&lowMap, &highMap})
    r->save(out);

  out.push_back(vmPages.size());
  out.insert(out.end(), vmPages.begin(), vmPages.end());

  for (const std::map<uint64_t, uint64_t> *m : {&farMaps, &shmMaps}) {
    out.push_back(m->size());

    for (auto &e : *m)
      out.insert(out.end(), {e.first, e.second});
  }

  out.push_back(shmIds.size());

  for (auto &e : shmIds)
    out.insert(out.end(), {e.first, (uint64_t)e.second});

  out.push_back(fileMaps.size());

  for (auto &e : fileMaps)
    out.insert(out.end(), {e.first, e.second.end, e.second.writable});

  return out;
}

void Syscalls::loadRanges(const std::vector<uint64_t> &words) {
  const uint64_t *w = words.data();
  mapsReady = *w++ != 0;

  for (AddrRanges *r : {&lowMap, &highMap})
    r->load(w);

  vmPages.clear();
  farMaps.clear();
  shmMaps.clear();
  shmIds.clear();
  fileMaps.clear();

  for (uint64_t n = *w++; n; n--)
    vmPages.insert(*w++);

  for (std::map<uint64_t, uint64_t> *m : {&farMaps, &shmMaps})
    for (uint64_t n = *w++; n; n--, w += 2)
      (*m)[w[0]] = w[1];

  for (uint64_t n = *w++; n; n--, w += 2)
    shmIds[w[0]] = (int)w[1];

  for (uint64_t n = *w++; n; n--, w += 3)
    fileMaps[w[0]] = {w[1], w[2] != 0};
}
