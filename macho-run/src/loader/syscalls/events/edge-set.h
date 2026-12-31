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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_EVENTS_EDGE_SET_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_EVENTS_EDGE_SET_H

// The edge-triggered sets of the host under kqueue: class EdgeSet.

#include <cerrno>
#include <ctime>
#include <unistd.h>
#ifdef __linux__
#include <sys/epoll.h>
#else
#include <sys/event.h>
#include <sys/types.h>
#endif

// Descriptors of the program in an edge-triggered set of the host, for one
// filter: epoll has one entry per descriptor, and one for both filters would
// report free space with every arrival. A thread can wait for the set with
// poll.
class EdgeSet {
public:
  EdgeSet(bool write) : write(write) {}

  ~EdgeSet() {
    if (set >= 0)
      close(set);
  }

  EdgeSet(const EdgeSet &) = delete;
  EdgeSet &operator=(const EdgeSet &) = delete;

  int fd() const { return set; }

  // The first edge follows at once if 'fd' is ready. False: the host has no
  // memory or descriptor for it.
  bool add(int fd);
  void remove(int fd);
  // Calls 'edge' with every descriptor that had an edge since the last call.
  template <class F> void take(F edge);

  // In the child of a fork.
  void forkChild() {
#ifndef __linux__
    // a kqueue is not inherited, and its number may belong to another file now
    set = -1;
#endif
  }

private:
  bool write;
  int set = -1;
};

#ifdef __linux__
template <class F> void EdgeSet::take(F edge) {
  epoll_event e[64];
  int n = set < 0 ? 0 : 64;

  while (n == 64) {
    n = epoll_wait(set, e, 64, 0);

    for (int i = 0; i < n; i++)
      edge(e[i].data.fd);
  }
}
#else
template <class F> void EdgeSet::take(F edge) {
  struct kevent e[64];
  const timespec now = {0, 0};
  int n = set < 0 ? 0 : 64;

  while (n == 64) {
    n = ::kevent(set, nullptr, 0, e, 64, &now);

    for (int i = 0; i < n; i++)
      edge((int)e[i].ident);
  }
}
#endif

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_EVENTS_EDGE_SET_H
