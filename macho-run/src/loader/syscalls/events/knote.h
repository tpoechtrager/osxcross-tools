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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_EVENTS_KNOTE_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_EVENTS_KNOTE_H

// The knotes and queues that the loader keeps, with the records and numbers of
// Darwin.

#include "syscalls/events/edge-set.h"
#include "syscalls/events/kqueue.h"
#include <memory>
#include <unordered_map>
#include <vector>
#include <cstdint>
#include <ctime>

struct KEvent {
  uint64_t ident;
  int16_t filter;
  uint16_t flags;
  uint32_t fflags;
  int64_t data;
  uint64_t udata;
  uint64_t ext[2];
};

static_assert(sizeof(KEvent) == 48, "kevent64_s");

namespace events {

enum : int16_t {
  F_READ = -1,
  F_WRITE = -2,
  F_VNODE = -4,
  F_PROC = -5,
  F_SIGNAL = -6,
  F_TIMER = -7,
  F_USER = -10,
};

enum : uint16_t {
  DARWIN_EV_ADD = 0x1,
  DARWIN_EV_DELETE = 0x2,
  DARWIN_EV_ENABLE = 0x4,
  DARWIN_EV_DISABLE = 0x8,
  DARWIN_EV_ONESHOT = 0x10,
  DARWIN_EV_CLEAR = 0x20,
  DARWIN_EV_RECEIPT = 0x40,
  DARWIN_EV_DISPATCH = 0x80,
  DARWIN_EV_ERROR = 0x4000,
  DARWIN_EV_EOF = 0x8000,
};

enum : uint32_t {
  DARWIN_NOTE_LOWAT = 0x1,
  // EVFILT_VNODE
  DARWIN_NOTE_DELETE = 0x1,
  DARWIN_NOTE_WRITE = 0x2,
  DARWIN_NOTE_EXTEND = 0x4,
  DARWIN_NOTE_ATTRIB = 0x8,
  DARWIN_NOTE_LINK = 0x10,
  DARWIN_NOTE_RENAME = 0x20,
  // EVFILT_PROC
  DARWIN_NOTE_EXIT = 0x80000000u,
  DARWIN_NOTE_EXIT_STATUS = 0x04000000u,
  // EVFILT_TIMER
  DARWIN_NOTE_SECONDS = 0x1,
  DARWIN_NOTE_USECONDS = 0x2,
  DARWIN_NOTE_NSECONDS = 0x4,
  DARWIN_NOTE_ABSOLUTE = 0x8,
  DARWIN_NOTE_MACHTIME = 0x100,
  // EVFILT_USER
  DARWIN_NOTE_TRIGGER = 0x01000000u,
  DARWIN_NOTE_FFAND = 0x40000000u,
  DARWIN_NOTE_FFOR = 0x80000000u,
  DARWIN_NOTE_FFCOPY = 0xc0000000u,
  DARWIN_NOTE_FFCTRL_MASK = 0xc0000000u,
  DARWIN_NOTE_FFLAGS_MASK = 0x00ffffffu,
};

enum class Kind { OTHER, FILE, PIPE, SOCKET, LISTEN };

// The number of connections that wait on the socket 'fd', 0 where the host does
// not tell, or -1 if it does not listen.
int64_t backlog(int fd);

} // namespace events

// One event that the program asked for. Its queue owns it.
struct Kqueues::Knote {
  // ident, filter, the flags of EV_ADD, the fflags and data of the filter,
  // udata, ext
  KEvent kev;
  bool disabled = false;
  bool dead = false; // reported with EV_ONESHOT: removed after the scan
  // in this scan: moved behind the others, as Darwin queues it again
  bool reported = false;
  events::Kind kind = events::Kind::OTHER;

  // EVFILT_READ and EVFILT_WRITE

  // an edge or a change of the knote since the last look
  bool fresh = true;
  // in the EdgeSet; without it, every look counts as an edge
  bool watched = false;
  int64_t lastData = -1; // EV_CLEAR: the data of the last look
  // a stream socket, whose end is final: with EV_CLEAR it is reported once,
  // until EV_ADD or EV_ENABLE; endHow has the POLLHUP and POLLERR of then
  bool stream = false, ended = false;
  short endHow = 0;
  // the host gives an edge for free space only if there was none (Linux: pipes,
  // TCP)
  bool noSpaceEdge = false;
  // noSpaceEdge: the program wrote, and the reader has not yet taken all of it
  bool sent = false;
  bool settling = false;      // the data can change without an edge
  timespec modified = {0, 0}; // a file: the last change that was seen

  // Darwin reports what is still there again after EV_ADD and EV_ENABLE.
  void reportAgain() {
    fresh = true;
    ended = false;
  }

  bool clear() const { return kev.flags & events::DARWIN_EV_CLEAR; }

  bool descriptor() const {
    return kev.filter == events::F_READ || kev.filter == events::F_WRITE;
  }

  // Whether a descriptor can have an event. False saves the system calls of
  // ready().
  bool look() const {
    return !clear() || kind == events::Kind::FILE || fresh || !watched ||
           sent || settling;
  }

  // EVFILT_TIMER: the next expiry (HUGE_VAL: none), 0 for a single one
  double next = 0, period = 0;
  uint64_t sigSeen = 0;   // EVFILT_SIGNAL: the count at the last report
  bool triggered = false; // EVFILT_USER
  int pidfd = -1;         // EVFILT_PROC
  int wd = -1;            // EVFILT_VNODE: the inotify watch
  uint32_t vnPending = 0;
  int64_t size = 0;
  uint64_t nlink = 0;
  uint32_t mode = 0, uid = 0, gid = 0;
};

// One kqueue. Kqueues owns it; its callers hold the lock of the loader.
struct Kqueues::Queue {
  int fd = -1, wfd = -1;
  uint64_t id = 0;
  // the first call decides: 1 kevent, 2 kevent64; the other one then fails with
  // EINVAL
  int flavor = 0;
  int inotifyFd = -1;
  std::vector<std::unique_ptr<Knote>> notes;
  // EVFILT_READ, EVFILT_WRITE
  EdgeSet edges[2] = {{false}, {true}};
  std::unordered_map<int, Knote *> byFd[2]; // the knotes in 'edges'
  // by inode: the knotes with noSpaceEdge and EV_CLEAR
  std::unordered_multimap<uint64_t, Knote *> senders;
};

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_EVENTS_KNOTE_H
