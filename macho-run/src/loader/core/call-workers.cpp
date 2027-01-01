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

#include "core/call-workers.h"
#include "core/machine.h"
#include "signals/signals.h"
#include "support/cpu-affinity.h"
#include "syscalls/syscalls.h"
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <system_error>
#include <thread>

struct CallWorkers::Worker {
  std::mutex mu; // protects turn
  std::condition_variable cv;
  // the worker runs, and the thread that runs the program waits for it
  bool turn = false;
  // done and error belong to the thread that has the turn
  bool done = false; // the system call has returned
  // The wait in the host is over. The worker makes it true without the turn,
  // under the lock of Signals::waitHost, which the scheduler waits in.
  std::atomic<bool> answered{false};
  std::exception_ptr error; // thrown by the system call

  void give(bool toWorker) {
    std::lock_guard<std::mutex> l(mu);
    turn = toWorker;
    cv.notify_one();
  }

  void await(bool worker) {
    std::unique_lock<std::mutex> l(mu);
    cv.wait(l, [&] { return turn == worker; });
  }
};

// the Worker of a worker thread, null on the others
static thread_local CallWorkers::Worker *self;

bool CallWorkers::onWorker() { return self; }

bool CallWorkers::answered(const Worker *w) { return w->answered; }

void CallWorkers::work(Worker &w) {
  self = &w;

  for (;;) {
    w.await(true);
    m.signals().workerBegins();

    try {
      m.syscalls().dispatch();
    } catch (...) {
      w.error = std::current_exception();
    }

    w.done = true;
    w.give(false);
  }
}

CallWorkers::Worker *CallWorkers::start() {
  Worker *w;

  if (!idle.empty()) {
    w = idle.back();
    idle.pop_back();
  } else {
    w = new Worker;
#ifdef __linux__
    native::RunnerAffinity *affinity = native::RunnerAffinity::ofThread();
    std::thread([this, w, affinity] {
      native::RunnerAffinity::share(affinity);
      work(*w);
    }).detach();
#else
    std::thread([this, w] { work(*w); }).detach();
#endif
  }

  w->done = false;
  return run(*w) ? nullptr : w;
}

bool CallWorkers::resume(Worker *w) { return run(*w); }

bool CallWorkers::run(Worker &w) {
  w.give(true);
  w.await(false);

  if (!w.done)
    return false;

  idle.push_back(&w);

  if (w.error) {
    std::exception_ptr e = w.error;
    w.error = nullptr;
    std::rethrow_exception(e);
  }

  return true;
}

void CallWorkers::waitBegins() {
  self->answered = false;
  self->give(false);
}

void CallWorkers::waitEnds() {
  m.signals().wakeWaitHost([] { self->answered = true; });
  self->await(true);
}

void CallWorkers::forkChild() {
  idle.clear(); // the memory stays: the threads of the parent were in it
}
