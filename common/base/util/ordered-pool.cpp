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


#include "common/base/util/ordered-pool.h"

#include <utility>

namespace util {

OrderedPool::OrderedPool(unsigned threadCount, size_t maxJobs)
    : nextStart(0), capacity(maxJobs ? maxJobs : 1), closed(false),
      aborted(false) {
  for (unsigned i = 0; i < (threadCount ? threadCount : 1); ++i) {
    std::unique_ptr<platform::Thread> thread(new platform::Thread);

    if (!thread->start([this] { work(); }))
      break;

    threads.push_back(std::move(thread));
  }
}

OrderedPool::~OrderedPool() {
  abort();
  threads.clear(); // joins
}

void OrderedPool::work() {
  platform::MutexLock lock(mutex);

  while (!aborted) {
    if (nextStart < slots.size()) {
      Slot *slot = &slots[nextStart++];
      slot->state = RUNNING;
      OrderedJob *job = slot->job.get();
      mutex.unlock();
      job->run();
      mutex.lock();
      // Only a finished job leaves the deque, so 'slot' is still valid.
      slot->state = DONE;
      resultReady.notifyAll();
      continue;
    }

    if (closed)
      break;

    workReady.wait(mutex);
  }
}

bool OrderedPool::submit(std::unique_ptr<OrderedJob> job) {
  platform::MutexLock lock(mutex);

  while (slots.size() >= capacity && !closed && !aborted)
    spaceReady.wait(mutex);

  if (closed || aborted || threads.empty())
    return false;

  Slot slot;
  slot.job = std::move(job);
  slot.state = QUEUED;
  slots.push_back(std::move(slot));
  workReady.notifyOne();
  return true;
}

void OrderedPool::close() {
  platform::MutexLock lock(mutex);
  closed = true;
  workReady.notifyAll();
  spaceReady.notifyAll();
  resultReady.notifyAll();
}

void OrderedPool::abort() {
  platform::MutexLock lock(mutex);
  aborted = true;
  workReady.notifyAll();
  spaceReady.notifyAll();
  resultReady.notifyAll();
}

std::unique_ptr<OrderedJob> OrderedPool::take() {
  platform::MutexLock lock(mutex);

  for (;;) {
    if (aborted)
      return std::unique_ptr<OrderedJob>();

    if (!slots.empty() && slots.front().state == DONE) {
      std::unique_ptr<OrderedJob> job = std::move(slots.front().job);
      slots.pop_front();
      // The oldest job is done, so it had started: nextStart counted it.
      --nextStart;
      spaceReady.notifyOne();
      return job;
    }

    if (slots.empty() && closed)
      return std::unique_ptr<OrderedJob>();

    resultReady.wait(mutex);
  }
}

} // namespace util
