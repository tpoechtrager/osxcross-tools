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
#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_EVENTS_WAKE_PIPE_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_EVENTS_WAKE_PIPE_H

// What wakes the threads that wait in kevent: a pipe of each, and the counts
// of the signals sent to the process.

#include <atomic>
#include <mutex>
#include <set>
#include <cstdint>

namespace events {

const int SignalCount = 32;
extern std::atomic<uint64_t> sigCount[SignalCount];
// a handler of the host counted a signal; the timer thread calls notifyNoted
extern std::atomic<bool> sigNoted;
// changes with every signal and notify: a waiter that saw it change rescans
extern std::atomic<uint64_t> generation;

extern std::mutex waitMu;
// the write ends of the pipes of the threads that wait in kevent
extern std::set<int> waiters;

// The pipe that ends the poll of one thread.
struct WakePipe {
  int fd[2] = {-1, -1};

  ~WakePipe();
  bool open();
  void drop();
};

extern std::set<WakePipe *> wakePipes; // of all threads; waitMu protects it
extern thread_local WakePipe wakePipe;

} // namespace events

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_EVENTS_WAKE_PIPE_H
