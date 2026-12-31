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
#include "syscalls/ipc/system-v.h"
#include "syscalls/kqueue.h"
#include "syscalls/memory/address-space.h"
#include "syscalls/memory/memory-calls.h"
#include "syscalls/process/children.h"

class Signals;
class Machine;
struct rusage;

class Syscalls {
public:
  explicit Syscalls(Machine &machine) : machine(machine) { adoptInherited(); }

  void dispatch();

  // The child of a vfork (syscalls/vfork.cpp, CpuHandler::callOfChild): run its
  // call here; the state of its mappings.
  void callOfChild(int fd);
  std::vector<uint64_t> saveRanges() const;
  void loadRanges(const std::vector<uint64_t> &words);

  // The posix_spawn attributes, with Darwin's flag values and signal sets.
  struct SpawnAttr {
    uint32_t flags = 0;
    int32_t pgroup = 0;
    // the mask of the child (POSIX_SPAWN_SETSIGMASK or the caller's)
    uint32_t sigmask = 0;
    uint32_t sigdefault = 0; // POSIX_SPAWN_SETSIGDEF
    uint32_t sigignored = 0; // the signals that the caller ignores
  };
  // Green threads: the current system call starts again on a worker
  // (CallWorkers), because it would stop all threads. It must not have changed
  // anything that the second attempt does not expect.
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
  Kqueues kqueues{machine, *this};
  DescriptorCalls files{machine, *this, descriptors, kqueues};

  enum class Action : uint32_t {
    DUP2 = 1,
    OPEN = 2,
    CLOSE = 3,
    INHERIT = 4,
    CHDIR = 5,
    FCHDIR = 6
  };

  struct SpawnAction {
    Action kind;
    int fd;
    int arg;
    int mode;
    std::string path;
  };

  void sysFork(bool share);
  bool parentRuns(uint64_t num);
  void dispatchCall();
  void serveCall(uint64_t num);
  void serveOtherCall(uint64_t num, uint64_t arg0, uint64_t arg1,
                      uint64_t arg2);
  // execve(path, argv, envp) and, without 'execve', execv(path, argv). Sets the
  // result itself, and only on failure.
  void execProgram(bool execve, uint64_t path, uint64_t argv, uint64_t envp,
                   uint64_t signalSets);
  void vforkCall();
  // With --trace: writes where the program called abort().
  void traceAbort();
  void dispatchTraced();
  std::vector<std::string> pointerVector(uint64_t addr);
  std::vector<std::string> processEnv(uint64_t addr);
  int startProcess(bool exec, std::string path, std::vector<std::string> argv,
                   std::vector<std::string> env,
                   const std::vector<SpawnAction> *actions,
                   const SpawnAttr *attr = nullptr);
  void adoptInherited();
  void inheritForExec(bool on);
  void applyActions(const std::vector<SpawnAction> &actions,
                    const SpawnAttr *attr);
  void sysWait(uint64_t r0, uint64_t r1, uint64_t r2);
  void sysProcess(uint64_t op, uint64_t a, uint64_t b);
  void writeUsage(uint64_t addr, const struct rusage &ru);
  void sysStat(uint64_t r0, uint64_t r1, uint64_t r2);
  void sysFileops(uint64_t r0);
  void sysSpawn(uint64_t r0);
  void sysSpawnLegacy(uint64_t r0, uint64_t r1, uint64_t r2);
  void sysClock(uint64_t kind);
  void sysHostInfo(uint64_t what);
  void sysTerminalInfo(uint64_t fd);
  void sysExtras(uint64_t op, uint64_t block);
  // a pseudo terminal that the program opened (extras.cpp)
  bool ownPty(int fd);
  // a descriptor of the program that is a terminal (extras.cpp)
  bool guestTerminal(int fd);
  void sysNet(uint64_t op, uint64_t block);
  void sysDyld(uint64_t req);
  void sysSysInfo(uint64_t what, uint64_t buf, uint64_t size);
  void sysSemOpen(uint64_t name, uint64_t oflag, uint64_t mode, uint64_t value);
  void sysSem(uint64_t op, uint64_t arg);

  // the host's sem_t of the guest's named semaphores, by number (null: closed)
  std::vector<void *> sems;
  void sysMachSession(uint64_t buf, uint64_t size);
  void sysRenameFlags(uint64_t block);
};

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_SYSCALLS_H
