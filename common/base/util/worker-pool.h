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

#ifndef OSXCROSS_COMMON_BASE_UTIL_WORKER_POOL_H
#define OSXCROSS_COMMON_BASE_UTIL_WORKER_POOL_H

// A pool of worker threads that run jobs, each while it holds a slot of a
// ThreadBudget. Jobs are taken from the queue in the order of submission
// (FIFO); how long they run, and in which order they end, is not defined.
// For jobs whose results must come back in order, see OrderedPool.
//
// At most 'maxJobs' jobs are queued or running, so that a producer has a
// bound: submit() blocks while the pool is full.
//
// Cancellation: abort() makes the jobs that are still in the queue run with
// cancelled = true, which only releases what they hold. A worker takes a
// slot of the budget before it takes a job, so a job never leaves the
// queue while its worker waits for a slot; abort() reaches it. A job that a
// worker took out of the queue before abort() runs normally. A worker that
// already waits for a slot is not woken by abort(); the budget cannot be
// cancelled.

#include <cstddef>
#include <deque>
#include <memory>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/base/util/thread-budget.h"

namespace util {

class WorkerJob {
public:
  virtual ~WorkerJob() {}

  // Runs on a worker. With 'cancelled', the pool was aborted: the job must
  // only release what it holds and report the failure. It must not throw.
  virtual void run(bool cancelled) = 0;
};

class WorkerPool {
public:
  // Starts 'threads' workers; 0 means 1. 'maxJobs' is the bound of queued
  // and running jobs; 0 means 1. The budget must outlive the pool.
  WorkerPool(ThreadBudget &budget, unsigned threads, size_t maxJobs);

  // Aborts, runs the queued jobs as cancelled and joins the workers.
  ~WorkerPool();

  WorkerPool(const WorkerPool &) = delete;
  WorkerPool &operator=(const WorkerPool &) = delete;

  // The number of workers that started. It is less than requested if the
  // system could not create all threads, and 0 if it could not create one;
  // submit() then fails.
  unsigned getThreadCount() const {
    return static_cast<unsigned>(threads.size());
  }

  // Takes the job. Blocks while 'maxJobs' jobs are queued or running. False,
  // and the job is destroyed, after abort() or without a worker.
  bool submit(std::unique_ptr<WorkerJob> job);

  // The jobs still in the queue run as cancelled; a job that a worker has
  // taken out of the queue runs normally. submit() fails from now on.
  void abort();

private:
  void work();

  ThreadBudget &budget;
  size_t maxJobs;
  platform::Mutex mutex;
  platform::Condition workReady;
  platform::Condition spaceReady;
  std::deque<std::unique_ptr<WorkerJob>> queue;
  size_t pending; // queued or running
  bool aborted;
  bool stopping;
  // Last, so that the workers are joined before the rest is destroyed.
  std::vector<std::unique_ptr<platform::Thread>> threads;
};

} // namespace util

#endif // OSXCROSS_COMMON_BASE_UTIL_WORKER_POOL_H
