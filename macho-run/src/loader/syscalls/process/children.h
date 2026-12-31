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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_PROCESS_CHILDREN_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_PROCESS_CHILDREN_H

// The processes that the program started: which of them it has not reaped yet,
// and the CPU time that the kernel does not count for them.

#include <atomic>
#include <set>
#include <string>
#include <vector>
#include <cstdint>

class Machine;

// Syscalls owns the one object. The callers hold the lock of the loader;
// calls that wait release it, so the counters below tell what other threads are
// doing meanwhile.
class Children {
public:
  explicit Children(Machine &machine) : machine(machine) {}

  // Around a call that starts a process.
  struct Starting {
    explicit Starting(Children &c);
    ~Starting();
    Children &c;
  };

  // ---- Start and end of the loader ----

  // Takes over the children that the loader before an execve listed in --child,
  // and ends its helper (--old-helper).
  void adoptInherited();

  // In the child of a fork: it has no children yet.
  void forkChild();

  // ---- Children come and go ----

  void childStarted(int pid);
  void childReaped(int pid);
  // children that are gone without a wait of the program
  void forgetReaped();

  const std::set<int> &all() const { return pids; }
  // the children that the pid of wait4 means
  std::vector<int> selectedChildren(int pid) const;
  // Whether a child process that the program started has not ended yet.
  bool childRunning() const;
  // the program has a parent here or has started a process
  bool otherProcesses() const;
  // whether a fork or posix_spawn call runs now
  bool isStarting() const { return starting > 0; }

  // ---- Threads that wait for any child ----

  // Around a wait of the host for any child.
  void beginWait();
  void endWait();
  bool waitingForChildren() const { return childWaits > 0; }
  // no child is left for those waits
  bool noneLeft() const { return childless; }

  // ---- CPU time ----

  // Before a process starts: makes the directory that the times go to.
  void prepareChildTimes();
  // Adds the times that the reaped child 'pid' has left to 'user' and 'system'.
  void takeChildTimes(int pid, uint64_t &user, uint64_t &system);
  // Counts times of a reaped child as those of the children of the program.
  void addReapedTimes(uint64_t user, uint64_t system);
  // Of reaped children, in addition to what the kernel counts.
  uint64_t reapedUserUs() const { return childUserUs; }
  uint64_t reapedSystemUs() const { return childSystemUs; }
  // At the end of this process, for the parent that reaps it: the CPU time that
  // the kernel does not give it.
  void reportTimes();

private:
  Machine &machine;
  // processes that the program started and did not reap yet
  std::set<int> pids;
  bool startedChild = false;
  int starting = 0; // fork and posix_spawn calls that run now
  // children that another thread reaped before the call that started them knew
  // them
  std::set<int> earlyReaped;
  // threads that wait for any child in the host
  int childWaits = 0;
  std::atomic<bool> childless{false}; // no child is left for them
  uint64_t childUserUs = 0, childSystemUs = 0;

  void waitsChanged();
};

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_PROCESS_CHILDREN_H
