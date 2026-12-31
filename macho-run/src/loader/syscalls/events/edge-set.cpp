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
#include "syscalls/events/edge-set.h"
#include <cstring>

#ifdef __linux__
bool EdgeSet::add(int fd) {
  if (set < 0) {
    LoaderFdLimit raised;
    set = loaderFd(epoll_create1(EPOLL_CLOEXEC));
  }

  epoll_event e;
  memset(&e, 0, sizeof e);
  e.events = EPOLLET | (write ? EPOLLOUT : EPOLLIN | EPOLLRDHUP);
  e.data.fd = fd;

  // EPERM: a file such as /dev/null, which is always ready and has no edges.
  return epoll_ctl(set, EPOLL_CTL_ADD, fd, &e) == 0 || errno == EPERM ||
         (errno == EEXIST && epoll_ctl(set, EPOLL_CTL_MOD, fd, &e) == 0);
}

void EdgeSet::remove(int fd) {
  epoll_event e;
  epoll_ctl(set, EPOLL_CTL_DEL, fd, &e);
}
#else
bool EdgeSet::add(int fd) {
  if (set < 0) {
    LoaderFdLimit raised;
    set = loaderFd(kqueue());
  }

  struct kevent e;
  EV_SET(&e, fd, write ? EVFILT_WRITE : EVFILT_READ, EV_ADD | EV_CLEAR, 0, 0,
         0);
  return ::kevent(set, &e, 1, nullptr, 0, nullptr) == 0;
}

void EdgeSet::remove(int fd) {
  struct kevent e;
  EV_SET(&e, fd, write ? EVFILT_WRITE : EVFILT_READ, EV_DELETE, 0, 0, 0);
  ::kevent(set, &e, 1, nullptr, 0, nullptr);
}
#endif
