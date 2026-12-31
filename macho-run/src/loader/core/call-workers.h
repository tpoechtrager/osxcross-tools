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

#ifndef OSXCROSS_MACHO_RUN_CORE_CALL_WORKERS_H
#define OSXCROSS_MACHO_RUN_CORE_CALL_WORKERS_H

// System calls of green threads that wait in the host. The program runs on one
// thread of the loader. A call that would block it is made by a worker, another
// thread of the loader, as with real threads: only one of them runs at a time,
// except while the worker waits in the host (Machine::HostWait). The program's
// other threads run meanwhile.

#include <memory>
#include <vector>

class Machine;

class CallWorkers {
public:
  struct Worker;

  explicit CallWorkers(Machine &m) : m(m) {}
  CallWorkers(const CallWorkers &) = delete;
  CallWorkers &operator=(const CallWorkers &) = delete;

  // Whether the calling thread of the loader is a worker.
  static bool onWorker();

  // Makes the system call of the current guest thread, up to its first wait.
  // Returns null when the call is done.
  Worker *start();
  // The guest thread of W is the current one again, and the host has answered:
  // goes on with the call. True: it is done.
  bool resume(Worker *w);
  // Whether the wait of W in the host is over.
  static bool answered(const Worker *w);

  // On a worker, around a wait in the host.
  void waitBegins();
  void waitEnds();

  // The child of a fork has no workers.
  void forkChild();

private:
  Machine &m;
  std::vector<Worker *> idle;

  void work(Worker &w);
  bool run(Worker &w);
};

#endif // OSXCROSS_MACHO_RUN_CORE_CALL_WORKERS_H
