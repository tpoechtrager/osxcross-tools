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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_SYSCALLS_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_SYSCALLS_H

#include <map>
#include <set>
#include <string>
#include <vector>
#include <cstdint>
#include "syscalls/files/descriptor-calls.h"
#include "syscalls/files/descriptors.h"
#include "syscalls/files/file-calls.h"
#include "syscalls/ipc/semaphores.h"
#include "syscalls/ipc/system-v.h"
#include "syscalls/events/kqueue.h"
#include "syscalls/memory/address-space.h"
#include "syscalls/memory/memory-calls.h"
#include "syscalls/process/children.h"
#include "syscalls/process/process-calls.h"
#include "syscalls/system/terminals.h"

class Signals;
class Machine;

// The system calls of the program. Machine owns the one object, which holds the
// state that lasts between calls in the objects below. A call runs on the
// thread of the loader that serves the thread of the program, or with green
// threads on a worker, with the lock of the loader, which some calls drop while
// they wait.
class Syscalls {
public:
  explicit Syscalls(Machine &machine) : machine(machine) {
    children.adoptInherited();
    descriptors.adoptInherited();
  }

  void dispatch();

  // The child of a vfork (syscalls/process/fork.cpp, CpuHandler::callOfChild):
  // run its call here; the state of its mappings.
  void callOfChild(int fd);
  std::vector<uint64_t> saveRanges();
  void loadRanges(const std::vector<uint64_t> &words);

  // Green threads: the current system call starts again on a worker
  // (CallWorkers), because it would stop all threads. The call runs a second
  // time from its start: before its first wait it must change nothing that the
  // second run does not expect. Whoever splits or reorders a call keeps the
  // wait in front of those changes.
  struct Deferred {};
  [[noreturn]] void defer() { throw Deferred(); }
  // Before a wait in the host: defers the call, unless willNotBlock says that
  // it does not block.
  void beforeWait() {
    if (!willNotBlock && cooperative())
      defer();
  }
  bool willNotBlock = false; // of the current system call
  // Before a transfer of N bytes on a socket, pipe or terminal: sets
  // willNotBlock, or defers the call. ALL: a read waits for all bytes.
  void beforeTransfer(int fd, bool forWrite, size_t n, bool all = false);
  void waitMaskBegin(uint32_t mask); // see Signals
  void waitMaskEnd();
  // A write failed with EPIPE: SIGPIPE for the thread, unless the socket FD has
  // SO_NOSIGPIPE.
  void brokenPipe(int fd);
  // green threads: a blocking host call of this thread would stop all of them
  bool cooperative() const;
  Signals &signals(); // of the machine
  // The processes that the program started.
  Children &childProcesses() { return children; }

  // The mappings of the program.
  AddressSpace &addressSpace() { return space; }

private:
  friend class DescriptorCalls;
  friend class Kqueues;
  Machine &machine;
  Children children{machine};
  Descriptors descriptors; // which descriptors are the program's
  // the mappings of the program, and the calls on them and on System V objects
  AddressSpace space{machine, descriptors};
  MemoryCalls memory{machine, space};
  SystemVIpc systemV{machine, space};
  NamedSemaphores semaphores{machine, *this};
  Kqueues kqueues{machine, *this};
  DescriptorCalls files{machine, *this, descriptors, kqueues};
  FileCalls fileCalls{machine, descriptors, files, space};
  Terminals terminals{machine, descriptors};
  ProcessCalls processCalls{machine, *this,   children, descriptors,
                            files,   kqueues, space};

  // ---- Dispatch (syscalls.cpp) ----

  bool parentRuns(uint64_t num);
  void dispatchCall();
  // The result of the call 'num' that fails with the errno 'error' of Darwin.
  void fail(uint64_t num, int error);
  void serveCall(uint64_t num);
  void serveOtherCall(uint64_t num, uint64_t arg0, uint64_t arg1,
                      uint64_t arg2);
  // With --trace: writes where the program called abort().
  void traceAbort();

  // ---- --trace (trace.cpp) ----

  // dispatchCall() with the line of the log.
  void dispatchTraced();

  // ---- Call::Extras (extras.cpp) ----

  // Returns what the program gets: a negative result is -errno of Darwin.
  int64_t sysExtras(uint64_t op, uint64_t block);

  // ---- Call::NET (network/) ----

  void sysNet(uint64_t op, uint64_t block);
};

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_SYSCALLS_H
