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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#ifndef XC_SDK_GEN_EXTRACT_BLOCK_POOL_H
#define XC_SDK_GEN_EXTRACT_BLOCK_POOL_H

// The threads that encode the xz blocks of all tarballs. The jobs run in the
// order of submission; each runs while it holds a slot of the ThreadBudget. A
// worker takes the slot before it takes the job, so a job that abort()
// finds in the queue runs as cancelled, also if a worker is already waiting
// for a slot for it.
// At most 'maxJobs' jobs are queued or running, so that the blocks of
// input that wait for an encoder have a bound: submit() blocks until a
// job ends.

#include <cstddef>
#include <deque>
#include <memory>
#include <vector>

#include "common/platform/platform.h"
#include "extract/thread-budget.h"

namespace extract {

class BlockJob {
public:
  virtual ~BlockJob() {}

  // Runs on a worker. With 'cancelled', the pool was aborted: the job must
  // only release what it holds and report the failure. It must not throw.
  virtual void run(bool cancelled) = 0;
};

class BlockPool {
public:
  // Starts 'threads' workers (at least 1). 'maxJobs' is at least 1.
  BlockPool(ThreadBudget &budget, unsigned threads, size_t maxJobs);

  // Aborts, runs the queued jobs as cancelled and joins the workers.
  ~BlockPool();

  BlockPool(const BlockPool &) = delete;
  BlockPool &operator=(const BlockPool &) = delete;

  // 0 if the system could not create a thread; submit() then fails.
  unsigned getThreadCount() const {
    return static_cast<unsigned>(threads.size());
  }

  // Takes the job. Blocks while 'maxJobs' jobs are queued or running. False,
  // and the job is deleted, after abort() or without a worker.
  bool submit(std::unique_ptr<BlockJob> job);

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
  std::deque<std::unique_ptr<BlockJob> > queue;
  size_t pending; // queued or running
  bool aborted;
  bool stopping;
  // Last, so that the workers are joined before the rest is destroyed.
  std::vector<std::unique_ptr<platform::Thread> > threads;
};

} // namespace extract

#endif // XC_SDK_GEN_EXTRACT_BLOCK_POOL_H
