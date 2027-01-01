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

#include "core/machine.h"
#include "signals/numbers.h"
#include "signals/signals.h"
#include "support/own-descriptors.h"
#include "support/terminal-settings.h"
#include "syscalls/syscalls.h"
#include "syscalls/system/mach-session.h"
#include <cerrno>
#include <new>
#include <pthread.h>
#include <signal.h>
#include <unistd.h>

using namespace signums;

pid_t Signals::fork() {
  sigset_t all, old;

  sigfillset(&all);
  pthread_sigmask(SIG_SETMASK, &all, &old);
  tmu.lock();
  wmu.lock();
  Kqueues::forkLock(true);
  m.cpu().forkLock(true);

  // named after the first process of the run: the child must not choose one of
  // its own
  machSessionDir();
  pid_t pid = ::fork();
  int e = errno;

  m.cpu().forkLock(false);
  Kqueues::forkLock(false);
  wmu.unlock();
  tmu.unlock();

  if (pid == 0) {
    childWatches = forkChild();
    childMask = old;
  } else {
    pthread_sigmask(SIG_SETMASK, &old, nullptr);
  }

  errno = e;
  return pid;
}

void Signals::childReady() {
  // The actions of the host are still those for the masks of all threads of the
  // parent: a signal that waits must not take the default action of one that
  // this thread blocks.
  masksChanged(&childMask);
  pthread_sigmask(SIG_SETMASK, &childMask, nullptr);

  if (childWatches)
    startWatcher();
}

// The child: only the current thread exists, no signal is pending and no timer
// runs. The actions, the mask and the alternate stack stay. True when the timer
// thread has to start again.
bool Signals::forkChild() {
  const uint64_t id = curId();

  m.cpu().forkedChild();
  m.markGuestChild();
  allowPoll();
  terminal::forked();

  for (auto it = threads.begin(); it != threads.end();) {
    if (it->first == id) {
      it->second.pending = 0;
      ++it;
      continue;
    }

    for (Frame &f : it->second.frames)
      m.cpu().contextFree(f.ctx);

    it = threads.erase(it);
  }

  procPending = 0;
  hostPending = 0;
  stopped = false;
  waitsEnd = false;
  kickIds.clear();
  urgent = fresh = false;
  refused = 0;
  repeatAt = runUntil = 0;
  hostWaiters.clear();
  fdWaits.clear();
  timerAt = timerInterval = 0;
  cpuAt[0] = cpuAt[1] = cpuInterval[0] = cpuInterval[1] = 0;

  if (!watcher.joinable())
    return false;

  // The thread is the parent's. Its handle and what it waited on start again.
  new (&watcher) std::thread;
  new (&tcv) std::condition_variable;

  for (int &fd : wakeFd) {
    close(fd);
    fd = -1;
  }

  return true;
}
