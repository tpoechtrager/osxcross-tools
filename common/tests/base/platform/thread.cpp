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

// Threads, mutexes, condition variables (base/platform/platform.h).

#include <cstdint>
#include <vector>

#include "common/base/platform/platform.h"
#include "test-framework/test.h"

namespace {

// A value that is shared by threads and guarded by a mutex.
struct Shared {
  platform::Mutex mutex;
  platform::Condition changed;
  long counter = 0;
  bool flag = false;
  int turn = 0;
};

} // unnamed namespace

TEST("getCpuCount returns at least one processor") {
  CHECK(platform::getCpuCount() >= 1);
  CHECK(platform::getCpuCount() < 100000);
}

TEST("Thread runs a function and join waits for it") {
  Shared shared;
  platform::Thread thread;
  REQUIRE(thread.start([&shared] {
    platform::sleepMilliseconds(50);
    platform::MutexLock lock(shared.mutex);
    shared.counter = 42;
  }));
  thread.join();
  platform::MutexLock lock(shared.mutex);
  CHECK_EQ(shared.counter, 42);
}

TEST("Thread joins twice, restarts and joins in the destructor") {
  Shared shared;
  {
    platform::Thread thread;
    thread.join();
    REQUIRE(thread.start([&shared] {
      platform::MutexLock lock(shared.mutex);
      ++shared.counter;
    }));
    // start() joins the thread that still runs.
    REQUIRE(thread.start([&shared] {
      platform::MutexLock lock(shared.mutex);
      ++shared.counter;
    }));
    thread.join();
    thread.join();
    REQUIRE(thread.start([&shared] {
      platform::sleepMilliseconds(30);
      platform::MutexLock lock(shared.mutex);
      ++shared.counter;
    }));
  }
  platform::MutexLock lock(shared.mutex);
  CHECK_EQ(shared.counter, 3);
}

TEST("a mutex protects a counter that many threads increment") {
  const int threadCount = 8;
  const int rounds = 20000;
  Shared shared;
  std::vector<platform::Thread *> threads;

  for (int i = 0; i < threadCount; ++i) {
    platform::Thread *thread = new platform::Thread;
    threads.push_back(thread);
    REQUIRE(thread->start([&shared] {
      for (int j = 0; j < rounds; ++j) {
        platform::MutexLock lock(shared.mutex);
        ++shared.counter;
      }
    }));
  }

  for (size_t i = 0; i < threads.size(); ++i) {
    threads[i]->join();
    delete threads[i];
  }

  CHECK_EQ(shared.counter, static_cast<long>(threadCount) * rounds);
}

TEST("a condition variable wakes a waiting thread") {
  Shared shared;
  platform::Thread thread;
  REQUIRE(thread.start([&shared] {
    platform::MutexLock lock(shared.mutex);

    while (!shared.flag)
      shared.changed.wait(shared.mutex);

    shared.counter = 7;
    shared.changed.notifyAll();
  }));
  platform::sleepMilliseconds(30);
  {
    platform::MutexLock lock(shared.mutex);
    CHECK_EQ(shared.counter, 0);
    shared.flag = true;
    shared.changed.notifyOne();

    while (shared.counter == 0)
      shared.changed.wait(shared.mutex);

    CHECK_EQ(shared.counter, 7);
  }
  thread.join();
}

TEST("two threads take turns with one condition variable") {
  const int rounds = 2000;
  Shared shared;
  platform::Thread thread;
  REQUIRE(thread.start([&shared] {
    for (int i = 0; i < rounds; ++i) {
      platform::MutexLock lock(shared.mutex);

      while (shared.turn != 1)
        shared.changed.wait(shared.mutex);

      ++shared.counter;
      shared.turn = 0;
      shared.changed.notifyAll();
    }
  }));

  for (int i = 0; i < rounds; ++i) {
    platform::MutexLock lock(shared.mutex);

    while (shared.turn != 0)
      shared.changed.wait(shared.mutex);

    shared.turn = 1;
    shared.changed.notifyAll();
  }

  thread.join();
  CHECK_EQ(shared.counter, rounds);
}

TEST("notifyAll wakes every waiting thread") {
  const int waiters = 5;
  Shared shared;
  platform::Thread threads[waiters];

  for (int i = 0; i < waiters; ++i) {
    REQUIRE(threads[i].start([&shared] {
      platform::MutexLock lock(shared.mutex);
      ++shared.turn; // the number of threads that wait
      shared.changed.notifyAll();

      while (!shared.flag)
        shared.changed.wait(shared.mutex);

      ++shared.counter;
    }));
  }

  {
    platform::MutexLock lock(shared.mutex);

    while (shared.turn != waiters)
      shared.changed.wait(shared.mutex);

    // A waiter increments 'turn' with the lock and then waits, and wait()
    // releases the lock only when the waiter is registered.
    shared.flag = true;
    shared.changed.notifyAll();
  }

  for (int i = 0; i < waiters; ++i)
    threads[i].join();

  CHECK_EQ(shared.counter, waiters);
}
