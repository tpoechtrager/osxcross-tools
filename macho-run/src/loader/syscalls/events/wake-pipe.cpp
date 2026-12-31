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

// kqueue, kevent, kevent64 and kevent_qos of Darwin: Call::Kqueue.
#include "support/own-descriptors.h"
#include "syscalls/events/kqueue.h"
#include "syscalls/events/wake-pipe.h"
#include <fcntl.h>
#include <unistd.h>

namespace events {

std::atomic<uint64_t> sigCount[SignalCount];
// a handler of the host counted a signal; the timer thread calls notifyNoted
std::atomic<bool> sigNoted{false};
// changes with every signal and notify: a waiter that saw it change rescans
std::atomic<uint64_t> generation{0};

std::mutex waitMu;
// the write ends of the pipes of the threads that wait in kevent
std::set<int> waiters;

std::set<WakePipe *> wakePipes;
thread_local WakePipe wakePipe;

// The caller holds waitMu.
void WakePipe::drop() {
  waiters.erase(fd[1]);

  for (int &f : fd) {
    if (f >= 0) {
      close(f);
      f = -1;
    }
  }
}

WakePipe::~WakePipe() {
  std::lock_guard<std::mutex> l(waitMu);
  drop();
  wakePipes.erase(this);
}

bool WakePipe::open() {
  if (fd[0] >= 0)
    return true;

  LoaderFdLimit raised;

  if (pipe(fd) != 0) {
    fd[0] = fd[1] = -1;
    return false;
  }

  for (int &f : fd) {
    f = loaderFd(f);
    fcntl(f, F_SETFD, FD_CLOEXEC);
    fcntl(f, F_SETFL, O_NONBLOCK);
  }

  std::lock_guard<std::mutex> l(waitMu);
  wakePipes.insert(this);
  return true;
}

} // namespace events

using namespace events;

void Kqueues::noteSignal(int sig) {
  if (sig > 0 && sig < SignalCount) {
    sigCount[sig].fetch_add(1);
    generation.fetch_add(1);
    sigNoted = true;
  }
}

void Kqueues::forkLock(bool on) {
  if (on)
    waitMu.lock();
  else
    waitMu.unlock();
}

void Kqueues::notifyNoted() {
  if (sigNoted.exchange(false))
    notify();
}

void Kqueues::notify() {
  generation.fetch_add(1);
  std::lock_guard<std::mutex> l(waitMu);

  for (int fd : waiters) {
    char c = 0;
    ssize_t n = write(fd, &c, 1);
    (void)n;
  }
}
