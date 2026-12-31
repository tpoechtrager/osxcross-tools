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

// poll and select.
#include "core/machine.h"
#include "guest/darwin-errors.h"
#include "signals/signals.h"
#include "syscalls/blocking.h"
#include "syscalls/network/network-call.h"
#include "syscalls/syscalls.h"
#include <cerrno>
#include <vector>
#include <poll.h>
#include <sys/resource.h>
#include <time.h>

namespace {

const FlagBit PollEvents[] = {
    {0x1, POLLIN},      {0x2, POLLPRI},     {0x4, POLLOUT},
    {0x8, POLLERR},     {0x10, POLLHUP},    {0x20, POLLNVAL},
    {0x40, POLLRDNORM}, {0x80, POLLRDBAND}, {0x100, POLLWRBAND},
};

} // namespace

int64_t NetCall::loadPollSet(PollSet &set, int &timeout) {
  const uint64_t nfds = a[1];

  set.raw.resize(nfds * 8);

  if (nfds && !mem.read(a[0], set.raw.data(), set.raw.size()))
    return -darwin::BAD_ADDRESS;

  set.host.resize(nfds);
  set.invalid.assign(nfds, 0);

  for (uint64_t i = 0; i < nfds; i++) {
    int32_t fd = (int32_t)get32(&set.raw[i * 8]);
    uint16_t ev;
    memcpy(&ev, &set.raw[i * 8 + 4], 2);

    if (fd >= 0 && !known(fd)) {
      set.invalid[i] = 1;
      fd = -1;
      timeout = 0; // POLLNVAL is an event: nothing to wait for
    }

    set.host[i].fd = fd;
    set.host[i].events = (short)mapBits(
        PollEvents, sizeof PollEvents / sizeof PollEvents[0], ev, true);
    set.host[i].revents = 0;
  }

  return 0;
}

// One poll of the host for at most 'ms' milliseconds (negative: no limit) that
// a signal ends. After an interruption that is not for this thread, the wait
// goes on for the time that is left.
int NetCall::pollHost(std::vector<pollfd> &hp, int ms, int64_t &interrupted) {
  timespec t0;
  clock_gettime(CLOCK_MONOTONIC, &t0);
  int n = 0;
  interrupted = blockingCall(machine, false, n, [&] {
    for (;;) {
      int left = ms;

      if (ms > 0) {
        timespec t;
        clock_gettime(CLOCK_MONOTONIC, &t);
        int64_t used =
            (t.tv_sec - t0.tv_sec) * 1000 + (t.tv_nsec - t0.tv_nsec) / 1000000;
        left = used >= ms ? 0 : (int)(ms - used);
      }

      int r = poll(hp.data(), (nfds_t)hp.size(), left);
      bool closed = false;

      // A descriptor that another thread closed during the wait: Linux
      // reports it when it looks again, Darwin waits on.
      for (size_t i = 0; r > 0 && i < hp.size(); i++) {
        if (hp[i].fd >= 0 && (hp[i].revents & POLLNVAL)) {
          hp[i].fd = -1;
          hp[i].revents = 0;
          closed = true;
          r--;
        }
      }

      if (r != 0 || !closed)
        return r;
    }
  });

  return n;
}

int64_t NetCall::storePollResults(PollSet &set) {
  const uint64_t nfds = a[1];
  int count = 0;

  for (uint64_t i = 0; i < nfds; i++) {
    int ev = (int)mapBits(PollEvents, sizeof PollEvents / sizeof PollEvents[0],
                          (unsigned short)set.host[i].revents, false);

    if (set.invalid[i])
      ev = 0x20;

    // Darwin reports the end of a pipe or terminal as readable too.
    if (ev & 0x10) {
      uint16_t requested;
      memcpy(&requested, &set.raw[i * 8 + 4], 2);
      ev |= requested & (0x1 | 0x40);
    }

    uint16_t rev = (uint16_t)ev;
    memcpy(&set.raw[i * 8 + 6], &rev, 2);

    if (ev)
      count++;
  }

  if (nfds && !mem.store(a[0], set.raw.data(), set.raw.size()))
    return -darwin::BAD_ADDRESS;

  return count;
}

// poll(fds, nfds, timeout in ms). Returns the number of descriptors with
// events, or 0 when the timeout ended.
int64_t NetCall::doPoll() {
  uint64_t nfds = a[1];
  int timeout = (int)(int32_t)a[2];

  // The limit of the program, as in the host's poll. It also bounds the size of
  // the lists below.
  rlimit rl;

  if (getrlimit(RLIMIT_NOFILE, &rl) != 0 || nfds > rl.rlim_cur)
    return -darwin::INVALID_ARGUMENT;

  PollSet set;

  if (int64_t r = loadPollSet(set, timeout))
    return r;

  std::vector<pollfd> &hp = set.host;

  // pselect passes its signal mask (a[3], the set in a[4]). It stays for the
  // handler when a signal ends the wait.
  struct WaitMask {
    Syscalls *calls;

    ~WaitMask() {
      if (calls)
        calls->waitMaskEnd();
    }
  } waitMask = {nullptr};

  // a[5]: select, which ends when one of its descriptors is closed.
  std::vector<int> selected;

  for (size_t i = 0; a[5] && i < hp.size(); i++)
    selected.push_back(hp[i].fd);

  Signals::FdWait closable(calls.signals(), selected.data(), selected.size());

  // Darwin's pselect returns ready descriptors and leaves the signal that its
  // mask would let in pending.
  if (a[3] && poll(hp.data(), (nfds_t)nfds, 0) > 0) {
    timeout = 0;
  } else if (a[3]) {
    calls.waitMaskBegin((uint32_t)a[4]);
    waitMask.calls = &calls;
  }

  // A signal ends the wait with EINTR, also with SA_RESTART.
  int64_t interrupted = 0;

  // Green threads: look first without waiting.
  if (calls.cooperative()) {
    calls.willNotBlock = true;

    if (pollHost(hp, 0, interrupted) == 0 && !interrupted && timeout != 0)
      calls.defer();

    timeout = 0;
  }

  int n = pollHost(hp, timeout, interrupted);

  if (interrupted) {
    waitMask.calls = nullptr;
    return interrupted;
  }

  if (n < 0)
    return fail(errno);

  return storePollResults(set);
}
