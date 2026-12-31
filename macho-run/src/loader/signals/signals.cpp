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

// The signals of the program, see signals/signals.h.
#include "core/machine.h"
#include "signals/host-signals.h"
#include "signals/numbers.h"
#include "signals/signals.h"
#include "core/scheduler.h"
#include <pthread.h>
#include <signal.h>
#include <unistd.h>

using namespace signums;
using hostsignals::instance;

Signals::~Signals() {
  if (watcher.joinable()) {
    {
      std::lock_guard<std::mutex> l(tmu);
      quit = true;
    }

    wake();
    watcher.join();
  }

  if (instance == this)
    instance = nullptr;

  for (auto &kv : threads) {
    for (Frame &f : kv.second.frames)
      if (m.hasCpu())
        m.cpu().contextFree(f.ctx);
  }

  for (int fd : wakeFd)
    if (fd >= 0)
      close(fd);
}

// A program starts with the signals ignored and blocked that its parent ignored
// and blocked. The loader keeps the mask as the program's and unblocks the
// signals on the host, where the masks of the program do not exist.
Signals::Signals(Machine &m) : m(m) {
  sigset_t blocked;

  if (pthread_sigmask(SIG_SETMASK, nullptr, &blocked) != 0)
    return;

  for (int s = 1; s < SIGNAL_COUNT; s++)
    if (toHost(s) && sigismember(&blocked, toHost(s)) == 1)
      startMask |= bit(s);

  sigemptyset(&blocked);
  pthread_sigmask(SIG_SETMASK, &blocked, nullptr);

  for (int s = 1; s < SIGNAL_COUNT; s++) {
    struct sigaction old;

    if (s == D_PIPE ? m.options().ignoresSigpipe
                    : toHost(s) && sigaction(toHost(s), nullptr, &old) == 0 &&
                          old.sa_handler == SIG_IGN) {
      act[s].handler = 1;
    }
  }

  abortIgnored = act[D_ABRT].handler == 1;

  if (act[D_CHLD].handler == 1) {
    // As on macOS, the program can still wait for its children: only its own
    // sigaction gives it SA_NOCLDWAIT.
    setHostAction(D_CHLD);
  }
}

uint64_t Signals::curId() { return m.scheduler().currentId(); }

Signals::Thread &Signals::cur() {
  Thread &t = threads[curId()];

  if (startMask) {
    t.mask = startMask & ~Unblockable;
    startMask = 0;
  }

  return t;
}

// Before a thread call: a new thread starts with the mask of its creator.
void Signals::threadCall(uint64_t num, uint64_t r0) {
  const ArchInfo &ai = m.arch();

  if (num == guest::Call::THREAD_CREATE) {
    uint64_t id = m.mem().readWord(r0 + 5 * ai.ws, ai.ws);
    const uint32_t mask = cur().mask;

    // Real threads: the number can be the one of a thread whose end the loader
    // has not seen yet.
    threadGone(id);
    threads[id].mask = mask;
    masksChanged();
  }
}

void Signals::threadGone(uint64_t id) {
  auto it = threads.find(id);

  if (it != threads.end()) {
    for (Frame &f : it->second.frames)
      m.cpu().contextFree(f.ctx);

    threads.erase(it);
    masksChanged();
  }

  std::lock_guard<std::mutex> l(tmu);
  kickIds.erase(id);
}
