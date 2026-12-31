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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_PROCESS_PROCESS_CALLS_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_PROCESS_PROCESS_CALLS_H

// The system calls on processes: execve, posix_spawn, fork, vfork, wait4, the
// ids and the resource limits.

#include "syscalls/process/start-process.h"
#include <string>
#include <vector>
#include <cstdint>

class AddressSpace;
class Children;
class DescriptorCalls;
class Descriptors;
class Kqueues;
class Machine;
class Syscalls;
struct rusage;

// Syscalls owns the one object. The callers hold the lock of the loader.
//
// Every method that serves a call returns what the program gets and sets no
// register: a value or -errno of Darwin, posix_spawn 0 or a positive errno.
class ProcessCalls {
public:
  ProcessCalls(Machine &machine, Syscalls &syscalls, Children &children,
               Descriptors &descriptors, DescriptorCalls &files,
               Kqueues &kqueues, AddressSpace &space)
      : machine(machine), syscalls(syscalls), children(children),
        descriptors(descriptors), files(files), kqueues(kqueues), space(space) {
  }

  // ---- Starting programs ----

  // execve(path, argv, envp) and, without 'execve', execv(path, argv). Returns
  // only on failure.
  int64_t exec(bool execve, uint64_t path, uint64_t argv, uint64_t envp,
               uint64_t signalSets);
  // posix_spawn with the request block of the runtime.
  int64_t spawn(uint64_t block);
  // posix_spawn(pid*, path, actions, attr, argv, envp) of older runtimes.
  int64_t spawnLegacy(uint64_t pidOut, uint64_t path, uint64_t actions);

  // ---- fork ----

  // fork, or with 'share' vfork: 0 in the child, its pid in the parent.
  int64_t forkProgram(bool share);
  // vfork, or -ENOTSUP, after which the runtime uses fork.
  int64_t vforkProgram();

  // ---- Waiting and the process itself ----

  int64_t waitFor(uint64_t pid, uint64_t statusOut, uint64_t options);
  // Ids, process groups, resource limits and getrusage, by the operation 'op'.
  int64_t processInfo(uint64_t op, uint64_t a, uint64_t b);

private:
  Machine &machine;
  Syscalls &syscalls;
  Children &children;
  Descriptors &descriptors;
  DescriptorCalls &files;
  Kqueues &kqueues;
  AddressSpace &space;

  // The strings of the array at 'addr' that ends with a null pointer.
  std::vector<std::string> pointerVector(uint64_t addr);
  // Those of them that have the form of an environment entry.
  std::vector<std::string> processEnv(uint64_t addr);
  // The file actions and attributes of POSIX_SPAWN_SETEXEC.
  void applyActions(const std::vector<SpawnAction> &actions,
                    const SpawnAttr *attr);
  void writeUsage(uint64_t addr, const struct rusage &ru);
};

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_PROCESS_PROCESS_CALLS_H
