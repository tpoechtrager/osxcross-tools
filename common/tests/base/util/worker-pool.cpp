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

// WorkerPool (base/util/worker-pool.h).

#include <atomic>
#include <memory>
#include <string>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/base/util/thread-budget.h"
#include "common/base/util/worker-pool.h"
#include "test-framework/test.h"

namespace {

// A flag that threads wait for.
class Gate {
public:
  Gate() : open(false) {}

  void wait() {
    platform::MutexLock lock(mutex);

    while (!open)
      changed.wait(mutex);
  }

  void release() {
    platform::MutexLock lock(mutex);
    open = true;
    changed.notifyAll();
  }

private:
  platform::Mutex mutex;
  platform::Condition changed;
  bool open;
};

// Counts how the jobs ran.
class Marking : public util::WorkerJob {
public:
  Marking(std::atomic<int> &normal, std::atomic<int> &cancelled)
      : normal(normal), cancelled(cancelled) {}

  void run(bool wasCancelled) override {
    (wasCancelled ? cancelled : normal)++;
  }

private:
  std::atomic<int> &normal;
  std::atomic<int> &cancelled;
};

// Takes part in the order of the jobs: waits for the gate (if any), then
// records its number.
class Recording : public util::WorkerJob {
public:
  Recording(int number, platform::Mutex &mutex, std::vector<int> &order,
            Gate *gate)
      : number(number), mutex(mutex), order(order), gate(gate) {}

  void run(bool) override {
    if (gate)
      gate->wait();

    platform::MutexLock lock(mutex);
    order.push_back(number);
  }

private:
  int number;
  platform::Mutex &mutex;
  std::vector<int> &order;
  Gate *gate;
};

// Sets a flag when it is destroyed.
class Tracked : public util::WorkerJob {
public:
  explicit Tracked(std::atomic<bool> &destroyed) : destroyed(destroyed) {}
  ~Tracked() override { destroyed = true; }

  void run(bool) override {}

private:
  std::atomic<bool> &destroyed;
};

// A job that says it started and then waits for the gate.
class Blocking : public util::WorkerJob {
public:
  Blocking(Gate &started, Gate &gate) : started(started), gate(gate) {}

  void run(bool) override {
    started.release();
    gate.wait();
  }

private:
  Gate &started;
  Gate &gate;
};

// Calls submit() from a thread of its own and records that it returned.
struct Submitter {
  Submitter(util::WorkerPool &pool, std::unique_ptr<util::WorkerJob> job)
      : pool(pool), job(std::move(job)), returned(false), accepted(false) {}

  bool start() {
    return thread.start([this] {
      accepted = pool.submit(std::move(job));
      returned = true;
    });
  }

  util::WorkerPool &pool;
  std::unique_ptr<util::WorkerJob> job;
  std::atomic<bool> returned;
  std::atomic<bool> accepted;
  platform::Thread thread;
};

} // unnamed namespace

TEST("an aborted pool runs the queued jobs as cancelled and refuses more") {
  std::atomic<int> normal(0);
  std::atomic<int> cancelled(0);
  util::ThreadBudget budget(1);

  {
    // The only slot is held, so the worker waits for it while all three jobs
    // stay in the queue.
    std::unique_ptr<util::BudgetSlot> held(new util::BudgetSlot(&budget));
    util::WorkerPool pool(budget, 1, 4);

    for (int i = 0; i < 3; i++)
      REQUIRE(pool.submit(
          std::unique_ptr<util::WorkerJob>(new Marking(normal, cancelled))));

    pool.abort();
    CHECK(!pool.submit(
        std::unique_ptr<util::WorkerJob>(new Marking(normal, cancelled))));
    held.reset();
  }

  // The destructor waits for the queue: every job ran once, as cancelled,
  // also the one whose worker was already waiting for the slot.
  CHECK_EQ(normal.load(), 0);
  CHECK_EQ(cancelled.load(), 3);
}

TEST("a job waiting for a slot is cancelled by abort") {
  std::atomic<int> normal(0);
  std::atomic<int> cancelled(0);
  util::ThreadBudget budget(1);
  std::unique_ptr<util::BudgetSlot> held(new util::BudgetSlot(&budget));

  {
    util::WorkerPool pool(budget, 1, 1);
    REQUIRE(pool.submit(
        std::unique_ptr<util::WorkerJob>(new Marking(normal, cancelled))));
    pool.abort();
    held.reset();
  }

  CHECK_EQ(normal.load(), 0);
  CHECK_EQ(cancelled.load(), 1);
}

TEST("the destructor runs the queued jobs as cancelled") {
  // Declared before the pool, which still uses them while it is destroyed.
  Gate started;
  Gate gate;
  std::atomic<int> normal(0);
  std::atomic<int> cancelled(0);
  std::atomic<int> extra(0);
  util::ThreadBudget budget(1);
  platform::Thread releaser;

  {
    util::WorkerPool pool(budget, 1, 1000);
    REQUIRE(pool.submit(
        std::unique_ptr<util::WorkerJob>(new Blocking(started, gate))));
    started.wait();

    for (int i = 0; i < 2; i++)
      REQUIRE(pool.submit(
          std::unique_ptr<util::WorkerJob>(new Marking(normal, cancelled))));

    // The first job runs and the two others are queued behind it. It may only
    // end once the destructor has aborted the pool, or the worker could take
    // a queued job normally. submit() fails from the abort on, which is how
    // this thread sees it. The pool is still alive then, because the
    // destructor cannot join before the gate is open. The jobs that this
    // thread submits before are queued like the two others.
    REQUIRE(releaser.start([&] {
      for (;;) {
        if (!pool.submit(std::unique_ptr<util::WorkerJob>(
                new Marking(normal, cancelled))))
          break;

        extra++;
        platform::sleepMilliseconds(1);
      }

      gate.release();
    }));
  }

  releaser.join();
  CHECK_EQ(normal.load(), 0);
  CHECK_EQ(cancelled.load(), 2 + extra.load());
}

TEST("a rejected job is destroyed") {
  std::atomic<bool> destroyed(false);
  util::ThreadBudget budget(1);
  util::WorkerPool pool(budget, 1, 1);
  pool.abort();
  CHECK(!pool.submit(std::unique_ptr<util::WorkerJob>(new Tracked(destroyed))));
  CHECK(destroyed.load());
}

TEST("the jobs leave the queue in the order of submission") {
  util::ThreadBudget budget(1);
  platform::Mutex mutex;
  std::vector<int> order;
  Gate gate;

  {
    util::WorkerPool pool(budget, 1, 8);

    for (int i = 0; i < 6; i++)
      REQUIRE(pool.submit(std::unique_ptr<util::WorkerJob>(
          new Recording(i, mutex, order, i == 0 ? &gate : nullptr))));

    gate.release();
  }

  CHECK_EQ(order.size(), 6u);

  for (size_t i = 0; i < order.size(); i++)
    CHECK_EQ(order[i], static_cast<int>(i));
}

TEST("submit blocks while maxJobs jobs are queued or running") {
  // Declared before the pool, which still uses them while it is destroyed.
  Gate started;
  Gate gate;
  std::atomic<int> normal(0);
  std::atomic<int> cancelled(0);
  util::ThreadBudget budget(1);
  util::WorkerPool pool(budget, 1, 1);
  REQUIRE(pool.submit(
      std::unique_ptr<util::WorkerJob>(new Blocking(started, gate))));
  started.wait();

  Submitter second(
      pool, std::unique_ptr<util::WorkerJob>(new Marking(normal, cancelled)));
  REQUIRE(second.start());

  // The first job runs and the pool is full, so the second submit() cannot
  // return. A correct pool never fails this check; it can only miss a bug.
  platform::sleepMilliseconds(100);
  CHECK(!second.returned.load());

  gate.release();
  second.thread.join();
  CHECK(second.accepted.load());
}

TEST("zero threads and zero maxJobs both mean one") {
  std::atomic<int> normal(0);
  std::atomic<int> cancelled(0);
  util::ThreadBudget budget(1);
  {
    util::WorkerPool pool(budget, 0, 0);
    CHECK_EQ(pool.getThreadCount(), 1u);

    // maxJobs is 1: submit() returns for the next job once the previous one
    // has ended.
    for (int i = 0; i < 3; i++)
      REQUIRE(pool.submit(
          std::unique_ptr<util::WorkerJob>(new Marking(normal, cancelled))));

    // The destructor would cancel a job that has not started.
    while (normal.load() != 3)
      platform::sleepMilliseconds(1);
  }

  CHECK_EQ(normal.load(), 3);
  CHECK_EQ(cancelled.load(), 0);
}

TEST("the busy threads never exceed the slots") {
  const unsigned slots = 3;
  const int jobs = 40;
  util::ThreadBudget budget(slots);
  std::atomic<int> busy(0);
  std::atomic<int> most(0);
  std::atomic<int> finished(0);
  std::atomic<int> entered(0);
  Gate allIn;

  class Counting : public util::WorkerJob {
  public:
    Counting(std::atomic<int> &busy, std::atomic<int> &most,
             std::atomic<int> &finished, std::atomic<int> &entered,
             Gate &allIn, int slots)
        : busy(busy), most(most), finished(finished), entered(entered),
          allIn(allIn), slots(slots) {}

    void run(bool cancelled) override {
      if (!cancelled) {
        int now = ++busy;
        int seen = most.load();

        while (now > seen && !most.compare_exchange_weak(seen, now)) {
        }

        // The first jobs wait until all slots are in use at once, so the
        // test does not depend on how the threads are scheduled. The others
        // only widen the window in which a budget that lets too many through
        // would be seen.
        if (now == slots)
          allIn.release();

        if (entered++ < slots)
          allIn.wait();
        else
          platform::sleepMilliseconds(1);

        --busy;
      }

      ++finished;
    }

  private:
    std::atomic<int> &busy;
    std::atomic<int> &most;
    std::atomic<int> &finished;
    std::atomic<int> &entered;
    Gate &allIn;
    int slots;
  };

  {
    // More threads than slots.
    util::WorkerPool pool(budget, 8, 20);

    for (int i = 0; i < jobs; i++)
      REQUIRE(pool.submit(std::unique_ptr<util::WorkerJob>(
          new Counting(busy, most, finished, entered, allIn,
                       static_cast<int>(slots)))));

    // The destructor would cancel the jobs that have not started.
    while (finished.load() != jobs)
      platform::sleepMilliseconds(5);
  }

  CHECK_EQ(finished.load(), jobs);
  CHECK_EQ(most.load(), static_cast<int>(slots));
  CHECK(most.load() <= static_cast<int>(slots));
}
