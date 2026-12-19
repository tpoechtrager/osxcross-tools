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

// OrderedPool (base/util/ordered-pool.h).

#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/base/util/ordered-pool.h"
#include "test-framework/test.h"

namespace {

// A value shared by the threads of a test.
struct Shared {
  platform::Mutex mutex;
  platform::Condition changed;
  size_t submitted = 0;
  size_t taken = 0;
  size_t maxInPool = 0;
  size_t finished = 0;
  bool open = false;
  bool producerDone = false;
  bool producerResult = false;
};

// The job of the tests: it computes a value from its index after 'delay'
// milliseconds of sleeping and 'spin' rounds of work, and waits for the
// gate if there is one.
class TestJob : public util::OrderedJob {
public:
  TestJob(size_t index, unsigned delay, unsigned spin, Shared *shared,
          bool useGate)
      : index(index), delay(delay), spin(spin), shared(shared),
        useGate(useGate), result(0), finishOrder(0) {}

  void run() override {
    if (delay)
      platform::sleepMilliseconds(delay);

    uint64_t value = index;

    for (unsigned i = 0; i < spin; ++i)
      value = value * 6364136223846793005ull + 1442695040888963407ull;

    platform::MutexLock lock(shared->mutex);

    while (useGate && !shared->open)
      shared->changed.wait(shared->mutex);

    result = value;
    finishOrder = ++shared->finished;
    shared->changed.notifyAll();
  }

  size_t index;
  unsigned delay;
  unsigned spin;
  Shared *shared;
  bool useGate;
  uint64_t result;
  size_t finishOrder;
};

uint64_t expected(size_t index, unsigned spin) {
  uint64_t value = index;

  for (unsigned i = 0; i < spin; ++i)
    value = value * 6364136223846793005ull + 1442695040888963407ull;

  return value;
}

std::unique_ptr<TestJob> takeJob(util::OrderedPool &pool) {
  util::OrderedJob *job = pool.take().release();
  return std::unique_ptr<TestJob>(static_cast<TestJob *>(job));
}

bool submitJob(util::OrderedPool &pool, TestJob *job) {
  return pool.submit(std::unique_ptr<util::OrderedJob>(job));
}

// Waits until 'condition' holds, at most 10 s. 'shared->mutex' is held.
template <typename Condition>
bool waitFor(Shared &shared, Condition condition) {
  for (int i = 0; i < 1000 && !condition(); ++i) {
    shared.mutex.unlock();
    platform::sleepMilliseconds(10);
    shared.mutex.lock();
  }

  return condition();
}

} // unnamed namespace

TEST("jobs with random durations come out in the order of submission") {
  const size_t jobCount = 3000;
  const unsigned spin = 50;
  Shared shared;
  util::OrderedPool pool(8, 24);
  REQUIRE(pool.getThreadCount() == 8);
  platform::Thread producer;
  REQUIRE(producer.start([&pool, &shared] {
    uint64_t state = 12345;

    for (size_t i = 0; i < jobCount; ++i) {
      state = state * 6364136223846793005ull + 1442695040888963407ull;
      // Most jobs take no time, some sleep for up to 3 ms, a few for 15 ms.
      const unsigned delay = (state >> 60) == 0 ? 15 : (state >> 33) % 4;
      const unsigned work = static_cast<unsigned>((state >> 40) % 2000);
      const bool ok =
          submitJob(pool, new TestJob(i, delay, spin + work, &shared, false));
      platform::MutexLock lock(shared.mutex);
      shared.producerResult = ok;
      ++shared.submitted;
    }

    pool.close();
  }));
  size_t outOfOrder = 0;
  size_t lastFinish = 0;
  size_t count = 0;
  uint64_t state = 12345;

  while (std::unique_ptr<TestJob> job = takeJob(pool)) {
    state = state * 6364136223846793005ull + 1442695040888963407ull;
    const unsigned work = static_cast<unsigned>((state >> 40) % 2000);
    CHECK_EQ(job->index, count);
    CHECK_EQ(job->result, expected(job->index, spin + work));

    if (job->finishOrder < lastFinish)
      ++outOfOrder;

    lastFinish = job->finishOrder;
    ++count;
  }

  producer.join();
  CHECK_EQ(count, jobCount);
  CHECK(shared.producerResult);
  // Without jobs that end in another order than they started, the test
  // would not show that the pool puts them in order.
  CHECK(outOfOrder > 10);
}

TEST("submit blocks when the pool holds as many jobs as its capacity") {
  const size_t capacity = 3;
  const size_t jobCount = 8;
  Shared shared;
  util::OrderedPool pool(2, capacity);
  platform::Thread producer;
  REQUIRE(producer.start([&pool, &shared] {
    for (size_t i = 0; i < jobCount; ++i) {
      submitJob(pool, new TestJob(i, 0, 1, &shared, true));
      platform::MutexLock lock(shared.mutex);
      ++shared.submitted;
      shared.changed.notifyAll();
    }

    platform::MutexLock lock(shared.mutex);
    shared.producerDone = true;
    shared.changed.notifyAll();
  }));
  {
    platform::MutexLock lock(shared.mutex);
    REQUIRE(waitFor(shared, [&shared] {
      return shared.submitted >= capacity;
    }));
  }
  // The producer has no reason to wait for 200 ms, except for a full pool.
  platform::sleepMilliseconds(200);
  {
    platform::MutexLock lock(shared.mutex);
    CHECK_EQ(shared.submitted, capacity);
    CHECK(!shared.producerDone);
    // The jobs wait for the gate, so no job is done and none can be taken.
    shared.open = true;
    shared.changed.notifyAll();
  }
  size_t count = 0;

  while (count < jobCount) {
    {
      platform::MutexLock lock(shared.mutex);
      ++shared.taken;
    }

    std::unique_ptr<TestJob> job = takeJob(pool);
    REQUIRE(job.get() != nullptr);
    CHECK_EQ(job->index, count);
    ++count;
    platform::MutexLock lock(shared.mutex);
    // The pool holds the jobs that are submitted and not taken. The
    // producer counts a job after submit() returns and 'taken' is counted
    // before take(), so the difference is never above the true number (and
    // can be negative) and the check cannot fail by timing.
    CHECK(static_cast<long>(shared.submitted) -
              static_cast<long>(shared.taken) <=
          static_cast<long>(capacity));
  }

  producer.join();
  CHECK(shared.producerDone);
  CHECK_EQ(shared.submitted, jobCount);
}

TEST("a slow first job holds back the finished jobs behind it") {
  Shared shared;
  util::OrderedPool pool(4, 8);
  REQUIRE(submitJob(pool, new TestJob(0, 150, 1, &shared, false)));

  for (size_t i = 1; i < 6; ++i)
    REQUIRE(submitJob(pool, new TestJob(i, 0, 1, &shared, false)));

  std::unique_ptr<TestJob> first = takeJob(pool);
  REQUIRE(first.get() != nullptr);
  CHECK_EQ(first->index, 0u);
  // The others were done before the first one.
  CHECK_EQ(first->finishOrder, 6u);

  for (size_t i = 1; i < 6; ++i) {
    std::unique_ptr<TestJob> job = takeJob(pool);
    REQUIRE(job.get() != nullptr);
    CHECK_EQ(job->index, i);
  }
}

TEST("close lets take return the jobs in the pool, then a null pointer") {
  Shared shared;
  util::OrderedPool pool(2, 10);

  for (size_t i = 0; i < 5; ++i)
    REQUIRE(submitJob(pool, new TestJob(i, 1, 1, &shared, false)));

  pool.close();
  CHECK(!submitJob(pool, new TestJob(5, 0, 1, &shared, false)));

  for (size_t i = 0; i < 5; ++i) {
    std::unique_ptr<TestJob> job = takeJob(pool);
    REQUIRE(job.get() != nullptr);
    CHECK_EQ(job->index, i);
  }

  CHECK(takeJob(pool).get() == nullptr);
  CHECK(takeJob(pool).get() == nullptr);
}

TEST("close of an empty pool ends take at once") {
  util::OrderedPool pool(3, 4);
  pool.close();
  CHECK(takeJob(pool).get() == nullptr);
}

TEST("take blocks until a job is submitted") {
  Shared shared;
  util::OrderedPool pool(2, 4);
  platform::Thread consumer;
  REQUIRE(consumer.start([&pool, &shared] {
    std::unique_ptr<TestJob> job = takeJob(pool);
    platform::MutexLock lock(shared.mutex);
    shared.producerResult = job.get() && job->index == 77;
    shared.producerDone = true;
    shared.changed.notifyAll();
  }));
  platform::sleepMilliseconds(100);
  {
    platform::MutexLock lock(shared.mutex);
    CHECK(!shared.producerDone);
  }
  REQUIRE(submitJob(pool, new TestJob(77, 0, 1, &shared, false)));
  consumer.join();
  CHECK(shared.producerDone);
  CHECK(shared.producerResult);
}

TEST("abort wakes a blocked producer and a blocked consumer") {
  Shared shared;
  util::OrderedPool pool(1, 1);
  REQUIRE(submitJob(pool, new TestJob(0, 0, 1, &shared, true)));
  platform::Thread producer;
  REQUIRE(producer.start([&pool, &shared] {
    // The pool is full: the gate holds the only job.
    const bool ok = submitJob(pool, new TestJob(1, 0, 1, &shared, true));
    platform::MutexLock lock(shared.mutex);
    shared.producerResult = ok;
    shared.producerDone = true;
    shared.changed.notifyAll();
  }));
  platform::Thread consumer;
  REQUIRE(consumer.start([&pool, &shared] {
    const bool got = takeJob(pool).get() != nullptr;
    platform::MutexLock lock(shared.mutex);
    shared.taken = got ? 1 : 0;
    shared.changed.notifyAll();
  }));
  platform::sleepMilliseconds(100);
  pool.abort();
  {
    // Let the running job end, so that the pool can end its worker.
    platform::MutexLock lock(shared.mutex);
    shared.open = true;
    shared.changed.notifyAll();
  }
  producer.join();
  consumer.join();
  CHECK(!shared.producerResult);
  CHECK_EQ(shared.taken, 0u);
  CHECK(!submitJob(pool, new TestJob(2, 0, 1, &shared, false)));
}

TEST("the destructor ends the workers and deletes the jobs that are left") {
  Shared shared;
  {
    util::OrderedPool pool(2, 50);

    for (size_t i = 0; i < 40; ++i)
      REQUIRE(submitJob(pool, new TestJob(i, 2, 1, &shared, false)));

    // Some jobs are done, some run, some wait; none is taken.
  }
  CHECK(shared.finished <= 40);
}

TEST("a pool with one worker and capacity one runs the jobs in turn") {
  Shared shared;
  util::OrderedPool pool(1, 1);
  platform::Thread producer;
  REQUIRE(producer.start([&pool, &shared] {
    for (size_t i = 0; i < 200; ++i)
      submitJob(pool, new TestJob(i, 0, 10, &shared, false));

    pool.close();
  }));
  size_t count = 0;

  while (std::unique_ptr<TestJob> job = takeJob(pool)) {
    CHECK_EQ(job->index, count);
    CHECK_EQ(job->result, expected(count, 10));
    ++count;
  }

  producer.join();
  CHECK_EQ(count, 200u);
}
