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

// fork with real threads under dynarmic.
#include "dynarmic.h"
#include <algorithm>
#include <unistd.h>

namespace dynarmic {
void DynarmicCpu::forkLock(bool on) {
  if (on)
    kickLock.lock();
  else
    kickLock.unlock();
}

// The other threads can no longer be interrupted: the watcher of the child must
// not find them.
void DynarmicCpu::forkedChild() {
  if (real) {
    std::lock_guard<std::mutex> l(kickLock);
    kickable.clear();
    kickable[currentThread->id] = currentThread;
  }
}

// Stops the other threads of the program, also those that start meanwhile. They
// are in the loader or wait in localCall then: none runs translated code or
// holds a lock of dynarmic. They stay so until releaseOthers. False: the
// program ends.
bool DynarmicCpu::holdOthers(std::vector<Thread *> &held) {
  for (bool again = true; again && !ended;) {
    again = false;

    for (auto &kv : threads) {
      Thread *t = kv.second;

      if (t == currentThread ||
          std::find(held.begin(), held.end(), t) != held.end())
        continue;

      held.push_back(t);
      t->inspected++;
      setStopped(*t);
      // releases the lock: the list of the threads may have changed
      waitStopped(*t);
      again = true;
      break;
    }
  }

  return !ended;
}

void DynarmicCpu::releaseOthers(std::vector<Thread *> &held) {
  for (Thread *t : held) {
    t->inspected--;
    setStopped(*t);
    t->stateCv.notify_all();
  }

  held.clear();
  dropEnded();
}

pid_t DynarmicCpu::forkProcess(const std::function<pid_t()> &hostFork) {
  if (!real)
    return hostFork();

  std::vector<Thread *> held;

  if (!holdOthers(held)) {
    releaseOthers(held);
    errno = EAGAIN;
    return -1;
  }

  const pid_t pid = hostFork();
  const int e = errno;

  if (pid == 0)
    becomeChild(*currentThread);
  else
    releaseOthers(held);

  errno = e;
  return pid;
}

// The child has only the thread T. The memory of the program is a copy.
void DynarmicCpu::becomeChild(Thread &t) {
  // The other threads are never deleted: they waited on their condition
  // variables, and destroying one with a waiter blocks.
  for (auto &w : spawnedThreads)
    if (w.get() != &t)
      w.release();

  spawnedThreads.erase(
      std::remove(spawnedThreads.begin(), spawnedThreads.end(), nullptr),
      spawnedThreads.end());
  threads.clear();
  threads[t.id] = &t;
  liveThreads = 1;
  primary = &t;
  t.suspended = t.inspected = t.stopWaiters = 0;
  t.stopped = false;
  t.heldSignal = 0;
  t.bySignal = false;
  t.wakeSent = false; // the child has no queued signals
  t.newState.clear();
  new (&t.stateCv) std::condition_variable;
  new (&threadEndCv) std::condition_variable;

  if (memFd >= 0) { // it is the memory of the parent
    close(memFd);
    memFd = -1;
    openMemory();
  }

  if (cache)
    cache->forked();

  startLimit();
}
} // namespace dynarmic
