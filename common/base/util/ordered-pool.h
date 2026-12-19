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

#ifndef OSXCROSS_COMMON_BASE_UTIL_ORDERED_POOL_H
#define OSXCROSS_COMMON_BASE_UTIL_ORDERED_POOL_H

// A thread pool that returns the results in the order of the jobs.
//
// A producer submits numbered jobs. Worker threads run them in parallel,
// and the consumer takes the finished jobs in the order of submission,
// whichever job ends first. At most 'capacity' jobs are in the pool, from
// submit() until take(), so that a fast producer or a slow consumer cannot
// make the results pile up: submit() blocks while the pool is full.
//
//   producer thread          workers (N)            consumer thread
//   submit(job) ---------->  job->run() ---------->  take() in order
//
// The producer and the consumer must be different threads (or the consumer
// must take between submits), else submit() waits for a take() that never
// comes.

#include <cstddef>
#include <deque>
#include <memory>
#include <vector>

#include "common/base/platform/platform.h"

namespace util {

// A unit of work. The object carries its input and, after run(), its result.
class OrderedJob {
public:
  virtual ~OrderedJob() {}

  // Runs on a worker thread. It must not throw.
  virtual void run() = 0;
};

class OrderedPool {
public:
  // Starts 'threads' workers (at least 1). 'capacity' is the number of
  // jobs the pool holds (at least 1); to keep all workers busy, it should
  // be larger than 'threads'.
  OrderedPool(unsigned threads, size_t capacity);

  // Ends the workers after their current jobs. The jobs that did not start
  // and the finished jobs that were not taken are deleted.
  ~OrderedPool();
  OrderedPool(const OrderedPool &) = delete;
  OrderedPool &operator=(const OrderedPool &) = delete;

  // The number of workers that run. It is less than requested if the system
  // could not create all threads, and 0 if it could not create one; submit()
  // then fails.
  unsigned getThreadCount() const {
    return static_cast<unsigned>(threads.size());
  }

  // Adds a job and takes its ownership. Blocks while the pool holds
  // 'capacity' jobs. False, and the job is deleted, after close() or
  // abort() or if there is no worker.
  bool submit(std::unique_ptr<OrderedJob> job);

  // No more jobs are submitted. take() returns the jobs that are in the pool
  // and then a null pointer.
  void close();

  // Stops at once: submit() and take() wake up and fail, and the workers do
  // not start another job. For errors in the producer or the consumer.
  void abort();

  // Returns the oldest job that was submitted and not taken, when it has
  // finished. Blocks until then. A null pointer after close() when no job is
  // left, or after abort().
  std::unique_ptr<OrderedJob> take();

private:
  enum State { QUEUED, RUNNING, DONE };

  struct Slot {
    std::unique_ptr<OrderedJob> job;
    State state;
  };

  void work();
  platform::Mutex mutex;
  platform::Condition workReady; // a job is queued, or the pool ends
  platform::Condition spaceReady;  // a slot is free, or the pool ends
  platform::Condition resultReady; // the oldest job is done, or the pool ends
  // The jobs in the order of submission. A deque keeps the addresses of its
  // elements when it grows at the end or loses its first element.
  std::deque<Slot> slots;
  size_t nextStart; // index in 'slots' of the first job that has not started
  size_t capacity;
  bool closed;
  bool aborted;
  // Last, so that the workers are joined before the rest is destroyed.
  std::vector<std::unique_ptr<platform::Thread> > threads;
};

} // namespace util

#endif // OSXCROSS_COMMON_BASE_UTIL_ORDERED_POOL_H
