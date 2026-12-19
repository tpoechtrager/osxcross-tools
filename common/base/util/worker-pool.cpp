/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#include "common/base/util/worker-pool.h"

#include <utility>

namespace util {

WorkerPool::WorkerPool(ThreadBudget &budget, unsigned threadCount,
                       size_t maxJobs)
    : budget(budget), maxJobs(maxJobs ? maxJobs : 1), pending(0),
      aborted(false), stopping(false) {
  for (unsigned i = 0; i < (threadCount ? threadCount : 1); i++) {
    std::unique_ptr<platform::Thread> thread(new platform::Thread);

    if (!thread->start([this] { work(); }))
      break;

    threads.push_back(std::move(thread));
  }
}

WorkerPool::~WorkerPool() {
  {
    platform::MutexLock lock(mutex);
    aborted = true;
    stopping = true;
    workReady.notifyAll();
    spaceReady.notifyAll();
  }

  threads.clear(); // joins
}

void WorkerPool::work() {
  platform::MutexLock lock(mutex);

  for (;;) {
    while (queue.empty() && !stopping)
      workReady.wait(mutex);

    if (queue.empty())
      return;

    // The slot comes first and the job leaves the queue afterwards, so that
    // abort() still reaches a job while its worker waits for the slot. A
    // worker that finds the queue empty again (another worker was faster)
    // gives the slot back.
    std::unique_ptr<BudgetSlot> slot;

    if (!aborted) {
      mutex.unlock();
      slot.reset(new BudgetSlot(&budget));
      mutex.lock();

      if (queue.empty())
        continue;
    }

    std::unique_ptr<WorkerJob> job = std::move(queue.front());
    queue.pop_front();
    const bool cancelled = aborted;
    mutex.unlock();
    job->run(cancelled);
    slot.reset();
    job.reset();
    mutex.lock();
    pending--;
    spaceReady.notifyAll();
  }
}

bool WorkerPool::submit(std::unique_ptr<WorkerJob> job) {
  platform::MutexLock lock(mutex);

  while (pending >= maxJobs && !aborted)
    spaceReady.wait(mutex);

  if (aborted || threads.empty())
    return false;

  queue.push_back(std::move(job));
  pending++;
  workReady.notifyOne();
  return true;
}

void WorkerPool::abort() {
  platform::MutexLock lock(mutex);
  aborted = true;
  spaceReady.notifyAll();
}

} // namespace util
