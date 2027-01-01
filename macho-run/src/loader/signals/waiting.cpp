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
#include "core/call-workers.h"
#include "core/host-wait.h"
#include "core/scheduler.h"
#include "guest/darwin-errors.h"
#include "signals/host-signals.h"
#include "syscalls/syscalls.h"
#include <algorithm>
#include <cstring>
#include <mutex>
#include <pthread.h>
#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace signums;
using hostsignals::onInterrupt;
using hostsignals::signalInCall;

namespace {
// The host signal that interrupts a loader thread in a blocking host call. The
// program never sees it.
int interruptSignal() {
#ifdef SIGRTMIN
  return SIGRTMIN + 3;
#else
  return SIGEMT;
#endif
}

// this loader thread is between hostCallBegin and hostCallEnd
thread_local bool inHostCall;
thread_local Signals::FdWait *fdWait;
} // namespace

// With real threads another thread can install the first handler while this one
// waits. The interrupting signal is not blocked before the timer thread exists
// (hostCallEnd), so its mask need not change then.
void Signals::hostCallBegin() {
  if (!interruptible && !m.cpu().realThreads() && !CallWorkers::onWorker())
    return;

  static std::once_flag once;
  std::call_once(once, [] {
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    // without SA_RESTART: the host call fails with EINTR
    sa.sa_handler = onInterrupt;
    sigemptyset(&sa.sa_mask);
    sigaction(interruptSignal(), &sa, nullptr);
  });

  {
    std::lock_guard<std::mutex> l(wmu);
    hostWaiters.push_back({pthread_self(), fdWait});
  }

  inHostCall = true;
  signalInCall = 0;

  if (interruptible) {
    sigset_t s;
    sigemptyset(&s);
    sigaddset(&s, interruptSignal());
    pthread_sigmask(SIG_UNBLOCK, &s, nullptr);
  }
}

bool Signals::callInterrupted() const { return signalInCall; }

// The signal stays blocked outside the host call, so that no other call of the
// loader fails with EINTR. One that comes too late waits for the next
// hostCallBegin and does nothing then.
void Signals::hostCallEnd() {
  if (!inHostCall)
    return;

  inHostCall = false;
  std::lock_guard<std::mutex> l(wmu); // no signal is sent meanwhile

  if (interruptible) {
    sigset_t s;
    sigemptyset(&s);
    sigaddset(&s, interruptSignal());
    pthread_sigmask(SIG_BLOCK, &s, nullptr);
  }

  for (size_t i = 0; i < hostWaiters.size(); i++) {
    if (pthread_equal(hostWaiters[i].first, pthread_self())) {
      hostWaiters.erase(hostWaiters.begin() + i);
      break;
    }
  }
}

// From the timer thread, whenever it interrupts the CPU and for 10 ms after
// that: a host signal that comes just before the host call blocks is lost.
void Signals::interruptHostCalls() {
  std::lock_guard<std::mutex> l(wmu);

  for (auto &w : hostWaiters)
    pthread_kill(w.first, interruptSignal());
}

Signals::FdWait::FdWait(Signals &signals, const int *fds, size_t n)
    : signals(signals), fds(fds), n(n) {
  std::lock_guard<std::mutex> l(signals.wmu);
  signals.fdWaits.push_back(this);
  fdWait = this;
}

Signals::FdWait::~FdWait() {
  std::lock_guard<std::mutex> l(signals.wmu);
  signals.fdWaits.erase(
      std::find(signals.fdWaits.begin(), signals.fdWaits.end(), this));
  fdWait = nullptr;
}

bool Signals::descriptorClosed() const { return fdWait && fdWait->closed(); }

// A host call that is about to block misses the host signal, so it is repeated
// until all calls on FD have ended. A thread that has not entered its call yet
// sees the mark (blockingCall).
void Signals::closing(int fd) {
  std::unique_lock<std::mutex> l(wmu);
  struct stat st;
  const FdWait::State state =
      !fdWaits.empty() && fstat(fd, &st) == 0 && S_ISFIFO(st.st_mode)
          ? FdWait::PIPE
          : FdWait::OTHER;

  for (FdWait *w : fdWaits)
    if (std::find(w->fds, w->fds + w->n, fd) != w->fds + w->n)
      w->state = state;

  for (;;) {
    bool waiting = false;

    for (auto &w : hostWaiters) {
      if (w.second && w.second->closed() &&
          std::find(w.second->fds, w.second->fds + w.second->n, fd) !=
              w.second->fds + w.second->n) {
        pthread_kill(w.first, interruptSignal());
        waiting = true;
      }
    }

    if (!waiting)
      return;

    l.unlock();
    usleep(100);
    l.lock();
  }
}

void Signals::interruptWaits(bool on) {
  std::lock_guard<std::mutex> l(tmu);

  if (on) {
    startWatcher();
    wake();
  }

  waitsEnd = on;
}

// The first signal that thread T takes now and that interrupts a call: a
// handler, or a default action that ends the program. Signals whose default
// action ignores them, and the stop signals, do not interrupt a call.
int Signals::interruptingSignal(Thread &t) {
  collectHost();
  uint32_t ready = (procPending | t.pending) & ~t.mask;

  for (int sig = 1; sig < SIGNAL_COUNT; sig++) {
    if (!(ready & bit(sig)))
      continue;

    if (sig == D_KILL || act[sig].handler > 1)
      return sig;

    if (act[sig].handler == 0) {
      switch (sig) {
      case D_URG:
      case D_CONT:
      case D_CHLD:
      case D_IO:
      case D_WINCH:
      case D_INFO:
      case D_STOP:
      case D_TSTP:
      case D_TTIN:
      case D_TTOU:
        continue;
      }

      return sig;
    }
  }

  return 0;
}

// Darwin restarts a call that a handler with SA_RESTART interrupted (read,
// write, the socket calls, wait4), except those that always fail with EINTR
// (poll, select, connect, the sleeps). The handler runs before the call
// returns.
int64_t Signals::interruptCall(bool restartable) {
  if (!interruptible)
    return 0;

  Thread &t = cur();
  int sig = interruptingSignal(t);

  if (!sig)
    return 0;

  t.sync = true;
  return restartable && act[sig].handler > 1 && (act[sig].flags & D_SA_RESTART)
             ? -Retry
             : -darwin::INTERRUPTED;
}

void Signals::waitMaskBegin(uint32_t mask) {
  Thread &t = cur();
  t.savedMask = t.mask;
  t.hasSaved = true;
  t.mask = mask & ~Unblockable;
  masksChanged();
}

void Signals::waitMaskEnd() {
  Thread &t = cur();

  if (t.hasSaved) {
    t.mask = t.savedMask;
    t.hasSaved = false;
    masksChanged();
  }
}

// The wait ends, and the signal is delivered when the thread continues, before
// the call returns.
bool Signals::takesSignal(uint64_t id) {
  Thread &t = threads[id];

  if (!interruptingSignal(t))
    return false;

  t.sync = true;
  return true;
}

void Signals::sysSigsuspend(Thread &t, uint32_t mask) {
  t.savedMask = t.mask;
  t.hasSaved = true;
  t.mask = mask & ~Unblockable;
  masksChanged();

  auto ready = [&]() {
    collectHost();
    return ((procPending | t.pending) & ~t.mask) != 0;
  };

  // The loader waits here for a signal from outside or from another thread.
  if (!ready()) {
    if (m.syscalls().cooperative()) {
      t.mask = t.savedMask;
      t.hasSaved = false;
      masksChanged();
      m.syscalls().defer();
    }

    if (!m.cpu().realThreads() && !m.scheduler().multi() && nextTimer() <= 0 &&
        !watcher.joinable() && !canArrive(~t.mask)) {
      t.mask = t.savedMask;
      t.hasSaved = false;
      throw Fail(EXIT_DEADLOCK,
                 "sigsuspend waits for a signal that nothing can send, " +
                     m.where());
    }

    // before tmu: the loader lock is taken while tmu is free
    HostWait unlocked(m);
    std::unique_lock<std::mutex> l(tmu);
    double wait = 0.05;

    if (timerAt > 0)
      wait = std::min(wait, timerAt - now());

    if (wait > 0 && !hostPending.load())
      tcv.wait_for(l, std::chrono::duration<double>(wait));
  }

  if (ready()) {
    // the handler runs with MASK; its sigreturn restores the mask from before
    m.setRet(-darwin::INTERRUPTED);
    t.sync = true;
    return;
  }

  t.mask = t.savedMask;
  t.hasSaved = false;
  masksChanged();
  m.setRet(1); // nothing yet: ask again
}

// sigwait(set): the number of a pending signal of SET, which is then no longer
// pending; 0: none yet, ask again. As sysSigsuspend, the loader waits a while
// itself when no other thread of the program can send one.
void Signals::sysSigwait(Thread &t, uint32_t set) {
  set &= ~Unblockable;

  auto take = [&]() {
    collectHost();
    uint32_t p = (procPending | t.pending) & set;

    if (!p)
      return 0;

    int sig = __builtin_ctz(p) + 1;

    if (t.pending & 1u << (sig - 1))
      t.pending &= ~(1u << (sig - 1));
    else
      procPending &= ~(1u << (sig - 1));

    return sig;
  };

  int sig = take();

  if (!sig) {
    m.syscalls().beforeWait();

    if (!m.cpu().realThreads() && !m.scheduler().multi() && nextTimer() <= 0 &&
        !watcher.joinable() && !canArrive(set)) {
      throw Fail(EXIT_DEADLOCK,
                 "sigwait waits for a signal that nothing can send, " +
                     m.where());
    }

    HostWait unlocked(m);
    std::unique_lock<std::mutex> l(tmu);
    double wait = 0.05;

    if (timerAt > 0)
      wait = std::min(wait, timerAt - now());

    if (wait > 0 && !hostPending.load())
      tcv.wait_for(l, std::chrono::duration<double>(wait));
  }

  if (!sig)
    sig = take();

  m.setRet(sig);
}

void Signals::waitHost(double seconds, bool signals,
                       const std::function<bool()> &over) {
  std::unique_lock<std::mutex> l(tmu);

  if (!(signals && hostPending.load()) && !over())
    tcv.wait_for(l, std::chrono::duration<double>(seconds));
}

void Signals::wakeWaitHost(const std::function<void()> &change) {
  std::lock_guard<std::mutex> l(tmu);
  change();
  tcv.notify_all();
}
