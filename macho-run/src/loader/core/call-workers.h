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
// except while the worker waits in the host (HostWait). The program's
// other threads run meanwhile.

#include <memory>
#include <vector>

class Machine;

// Owned by Machine. start(), resume() and forkChild() are called on the thread
// that runs the program, waitBegins() and waitEnds() on a worker. The turn
// passes between the two under the mutex of the Worker, so only one thread at a
// time uses the loader. Workers are made when needed, used again and never end.
class CallWorkers {
public:
  struct Worker; // a thread of the loader and its turn (call-workers.cpp)

  explicit CallWorkers(Machine &m) : m(m) {}
  CallWorkers(const CallWorkers &) = delete;
  CallWorkers &operator=(const CallWorkers &) = delete;

  // Whether the calling thread of the loader is a worker.
  static bool onWorker();

  // Makes the system call of the current thread of the program, up to its first
  // wait. Returns null when the call is done.
  Worker *start();
  // The thread of the program that W stands for is the current one again, and
  // the host has answered: goes on with the call. True: it is done.
  bool resume(Worker *w);
  // Whether the wait of W in the host is over.
  static bool answered(const Worker *w);

  // On a worker, around a wait in the host.
  void waitBegins();
  void waitEnds();

  // The child of a fork has no workers.
  void forkChild();

private:
  Machine &m; // set once
  // the workers without a call; only the thread that runs the program uses it
  std::vector<Worker *> idle;

  // The loop of a worker: one system call for each turn.
  void work(Worker &w);
  // Gives W the turn and waits until it comes back. True: its call is done, and
  // W is idle again; an exception of the call is thrown here.
  bool run(Worker &w);
};

#endif // OSXCROSS_MACHO_RUN_CORE_CALL_WORKERS_H
