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

// sigwait: takes a pending signal of a set without running its handler, see
// syscalls/signals.h.
#include "core/host-wait.h"
#include "core/machine.h"
#include "core/scheduler.h"
#include "signals/signals.h"
#include "syscalls/syscalls.h"

namespace {
const uint32_t Unblockable = 1u << (9 - 1) | 1u << (17 - 1); // SIGKILL, SIGSTOP
} // namespace

// sigwait(set): the number of a pending signal of SET, which is then no longer
// pending; 0: none yet, ask again. As sysSigsuspend, the loader waits a while
// itself when no other thread of the guest can send one.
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

    if (!m.cpu().realThreads() && !m.scheduler().multi() && timerAt <= 0 &&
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
