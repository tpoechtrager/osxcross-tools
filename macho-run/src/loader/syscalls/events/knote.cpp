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

// The changes of kevent: knotes are added, changed and removed.
#include "core/machine.h"
#include "guest/darwin-errors.h"
#include "signals/signals.h"
#include "support/own-descriptors.h"
#include "syscalls/events/knote.h"
#include "syscalls/events/wake-pipe.h"
#include "syscalls/syscalls.h"
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <netinet/in.h>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/inotify.h>
#include <sys/syscall.h>
#endif
#ifdef __APPLE__
#include <libproc.h>
#endif

using namespace events;

namespace events {

int64_t backlog(int fd) {
#ifdef __APPLE__ // getsockopt has no SO_ACCEPTCONN
  socket_fdinfo info;
  const bool known = proc_pidfdinfo(getpid(), fd, PROC_PIDFDSOCKETINFO, &info,
                                    sizeof info) == (int)sizeof info;

  return known && info.psi.soi_options & SO_ACCEPTCONN ? info.psi.soi_qlen : -1;
#else
  int on = 0;
  socklen_t len = sizeof on;

  return getsockopt(fd, SOL_SOCKET, SO_ACCEPTCONN, &on, &len) == 0 && on ? 0
                                                                         : -1;
#endif
}

} // namespace events

namespace {

#ifdef __linux__
int pidfdOpen(int pid) {
#ifdef SYS_pidfd_open
  LoaderFdLimit raised;
  int fd = loaderFd((int)syscall(SYS_pidfd_open, pid, 0));

  if (fd >= 0)
    fcntl(fd, F_SETFD, FD_CLOEXEC);

  return fd;
#else
  (void)pid;
  return -1;
#endif
}
#endif

} // namespace

// The current file of the descriptor of 'k' joins the edges of 'q'.
void Kqueues::watch(Queue &q, Knote &k) {
  const bool write = k.kev.filter == F_WRITE;
  const int fd = (int)k.kev.ident;

  k.fresh = true;
  k.watched = q.edges[write].add(fd);
  q.byFd[write][fd] = &k;
}

void Kqueues::unwatch(Queue &q, Knote &k) {
  const bool write = k.kev.filter == F_WRITE;
  const int fd = (int)k.kev.ident;

  if (k.watched) {
    q.edges[write].remove(fd);
    k.watched = false;
  }

  q.byFd[write].erase(fd);
}

void Kqueues::detach(Queue &q, Knote &k) {
  if (k.descriptor() && k.kind != Kind::FILE) {
    unwatch(q, k);

    for (auto it = q.senders.begin(); k.noSpaceEdge && it != q.senders.end();
         ++it) {
      if (it->second == &k) {
        q.senders.erase(it);
        break;
      }
    }
  }

  if (k.pidfd >= 0) {
    close(k.pidfd);
    k.pidfd = -1;
  }

#ifdef __linux__
  if (k.wd >= 0) {
    bool shared = false;

    for (auto &o : q.notes)
      shared |= o.get() != &k && o->wd == k.wd;

    if (!shared)
      inotify_rm_watch(q.inotifyFd, k.wd);

    k.wd = -1;
  }
#else
  (void)q;
#endif
}

// EVFILT_VNODE: what the file is like now, and the watch of the host.
int Kqueues::attachVnode(Queue &q, Knote &k, const struct stat &st) {
  if (!S_ISREG(st.st_mode) && !S_ISDIR(st.st_mode) && !S_ISLNK(st.st_mode))
    return darwin::INVALID_ARGUMENT;

  k.size = st.st_size;
  k.nlink = st.st_nlink;
  k.mode = st.st_mode;
  k.uid = st.st_uid;
  k.gid = st.st_gid;
#ifdef __linux__
  const int fd = (int)k.kev.ident;

  if (q.inotifyFd < 0) {
    LoaderFdLimit raised;
    q.inotifyFd = loaderFd(inotify_init1(IN_NONBLOCK | IN_CLOEXEC));
  }

  if (q.inotifyFd >= 0) {
    std::string path = "/proc/self/fd/" + std::to_string(fd);
    k.wd = inotify_add_watch(q.inotifyFd, path.c_str(),
                             IN_MODIFY | IN_ATTRIB | IN_MOVE_SELF |
                                 IN_DELETE_SELF | IN_CREATE | IN_DELETE |
                                 IN_MOVED_FROM | IN_MOVED_TO);
  }
#endif
  return 0;
}

// EVFILT_READ and EVFILT_WRITE: watches the pipe or socket.
int Kqueues::attachTransfer(Queue &q, Knote &k, const struct stat &st) {
#ifdef __linux__
  const KEvent &e = k.kev;
  const int fd = (int)e.ident;

  if (e.filter == F_WRITE) {
    int protocol = 0;
    socklen_t len = sizeof protocol;
    k.noSpaceEdge =
        k.kind == Kind::PIPE ||
        (k.kind == Kind::SOCKET &&
         getsockopt(fd, SOL_SOCKET, SO_PROTOCOL, &protocol, &len) == 0 &&
         protocol == IPPROTO_TCP);

    if (k.noSpaceEdge && k.clear())
      q.senders.emplace(st.st_ino, &k);
  }
#endif

  int type = 0;
  socklen_t typeLen = sizeof type;
  k.stream =
      k.kind == Kind::SOCKET &&
      getsockopt((int)k.kev.ident, SOL_SOCKET, SO_TYPE, &type, &typeLen) == 0 &&
      type == SOCK_STREAM;

  if (k.kind == Kind::FILE)
    k.watched = true; // ready() compares the size and time
  else
    watch(q, k);

  return 0;
}

// The filters of a descriptor: check it and find out what it is.
int Kqueues::attachDescriptor(Queue &q, Knote &k) {
  KEvent &e = k.kev;
  int fd = (int)e.ident;
  struct stat st;

  if (e.ident > 0x7fffffff || !calls.descriptors.mayBeUsed(fd) ||
      fstat(fd, &st) != 0) {
    return darwin::BAD_DESCRIPTOR;
  }

  if (S_ISREG(st.st_mode))
    k.kind = Kind::FILE;
  else if (S_ISFIFO(st.st_mode))
    k.kind = Kind::PIPE;
  else if (S_ISSOCK(st.st_mode))
    k.kind = backlog(fd) >= 0 ? Kind::LISTEN : Kind::SOCKET;

  if (e.filter != F_VNODE)
    return attachTransfer(q, k, st);

  return attachVnode(q, k, st);
}

// EVFILT_PROC.
int Kqueues::attachProcess(Knote &k) {
  const KEvent &e = k.kev;

  if (e.ident > 0x7fffffff || (int)e.ident <= 0 ||
      (kill((int)e.ident, 0) != 0 && errno == ESRCH)) {
    return darwin::NO_PROCESS;
  }

#ifdef __linux__
  k.pidfd = pidfdOpen((int)e.ident);
#endif
  return 0;
}

// EVFILT_TIMER: the unit and the first expiry.
int Kqueues::attachTimer(Knote &k) {
  const KEvent &e = k.kev;

  uint32_t unit = e.fflags & (DARWIN_NOTE_SECONDS | DARWIN_NOTE_USECONDS |
                              DARWIN_NOTE_NSECONDS | DARWIN_NOTE_MACHTIME);

  if (unit & (unit - 1))
    return darwin::INVALID_ARGUMENT;

  double scale = unit == DARWIN_NOTE_SECONDS    ? 1
                 : unit == DARWIN_NOTE_USECONDS ? 1e-6
                 : unit == DARWIN_NOTE_NSECONDS ? 1e-9
                 : unit == DARWIN_NOTE_MACHTIME
                     ? (m.arch().a64 ? 125e-9 / 3 : 1e-9)
                     : 1e-3;
  double t = e.data > 0 ? (double)e.data * scale : 0;

  if (e.fflags & DARWIN_NOTE_ABSOLUTE) {
    k.next = mono() + (t - real());
    k.period = 0;
  } else {
    k.next = mono() + t;
    k.period = e.flags & DARWIN_EV_ONESHOT ? 0 : t;
  }

  return 0;
}

// A new knote: check the identifier and start watching it. Returns an errno of
// Darwin.
int Kqueues::attach(Queue &q, Knote &k) {
  KEvent &e = k.kev;

  switch (e.filter) {
  case F_READ:
  case F_WRITE:
  case F_VNODE:
    return attachDescriptor(q, k);

  case F_PROC:
    return attachProcess(k);

  case F_SIGNAL:
    if (e.ident >= (uint64_t)SignalCount)
      return darwin::INVALID_ARGUMENT;

    k.sigSeen = sigCount[e.ident].load();
    m.signals().watchSignal((int)e.ident);
    return 0;

  case F_TIMER:
    return attachTimer(k);

  case F_USER:
    return 0;

  default:
    return darwin::INVALID_ARGUMENT;
  }
}

// One entry of the change list. Returns an errno of Darwin, 0 for success.
int Kqueues::apply(Queue &q, const KEvent &ch) {
  Knote *k = nullptr;
  size_t at = 0;

  for (size_t i = 0; i < q.notes.size(); i++) {
    if (q.notes[i]->kev.ident == ch.ident &&
        q.notes[i]->kev.filter == ch.filter) {
      k = q.notes[i].get();
      at = i;
      break;
    }
  }

  switch (ch.filter) {
  case F_READ:
  case F_WRITE:
  case F_VNODE:
  case F_PROC:
  case F_SIGNAL:
  case F_TIMER:
  case F_USER:
    break;
  default:
    return darwin::INVALID_ARGUMENT;
  }

  if (ch.flags & DARWIN_EV_DELETE) {
    if (!k)
      return darwin::NO_ENTRY;

    detach(q, *k);
    q.notes.erase(q.notes.begin() + at);
    return 0;
  }

  if (!k) {
    if (!(ch.flags & DARWIN_EV_ADD))
      return darwin::NO_ENTRY;

    std::unique_ptr<Knote> n(new Knote);
    n->kev = ch;
    n->disabled = (ch.flags & DARWIN_EV_DISABLE) != 0;
    n->triggered = ch.filter == F_USER && (ch.fflags & DARWIN_NOTE_TRIGGER);
    n->kev.fflags &= ch.filter == F_USER ? ~DARWIN_NOTE_TRIGGER : ~0u;

    if (int err = attach(q, *n)) {
      detach(q, *n);
      return err;
    }

    q.notes.push_back(std::move(n));
    notify();
    return 0;
  }

  k->kev.udata = ch.udata;

  if (ch.flags & (DARWIN_EV_ADD | DARWIN_EV_ENABLE))
    k->reportAgain();

  if (ch.flags & DARWIN_EV_ADD) {
    k->kev.ext[0] = ch.ext[0];
    k->kev.ext[1] = ch.ext[1];

    if (ch.filter != F_USER) {
      k->kev.fflags = ch.fflags;
      k->kev.data = ch.data;
    }

    if (ch.filter == F_TIMER)
      attach(q, *k); // starts the timer again
  }

  if (ch.filter == F_USER) {
    uint32_t v = ch.fflags & DARWIN_NOTE_FFLAGS_MASK;

    switch (ch.fflags & DARWIN_NOTE_FFCTRL_MASK) {
    case DARWIN_NOTE_FFAND:
      k->kev.fflags &= v;
      break;
    case DARWIN_NOTE_FFOR:
      k->kev.fflags |= v;
      break;
    case DARWIN_NOTE_FFCOPY:
      k->kev.fflags = v;
      break;
    }

    if (ch.fflags & DARWIN_NOTE_TRIGGER)
      k->triggered = true;
  }

  if (ch.flags & DARWIN_EV_DISABLE)
    k->disabled = true;

  if (ch.flags & DARWIN_EV_ENABLE)
    k->disabled = false;

  notify();
  return 0;
}
