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

// Which events the knotes of a queue have (Kqueues::collect and ready).
#include "signals/signals.h"
#include "syscalls/events/knote.h"
#include "syscalls/events/wake-pipe.h"
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __linux__
#include <linux/sockios.h>
#include <sys/inotify.h>
#endif

using namespace events;

#ifdef __linux__
void Kqueues::readInotify(Queue &q) {
  if (q.inotifyFd < 0)
    return;

  alignas(inotify_event) char buf[4096];

  for (;;) {
    ssize_t n = read(q.inotifyFd, buf, sizeof buf);

    if (n <= 0)
      return;

    for (ssize_t off = 0; off < n;) {
      const inotify_event *ie = (const inotify_event *)(buf + off);
      off += sizeof(inotify_event) + ie->len;

      for (auto &kp : q.notes) {
        Knote &k = *kp;

        if (k.wd != ie->wd || k.kev.filter != F_VNODE)
          continue;

        uint32_t f = 0;
        struct stat st;
        bool have = fstat((int)k.kev.ident, &st) == 0;

        if (ie->mask & IN_MODIFY) {
          f |= DARWIN_NOTE_WRITE;

          if (have && st.st_size > k.size)
            f |= DARWIN_NOTE_EXTEND;
        }

        if (ie->mask & IN_ATTRIB && have) {
          if (st.st_nlink != k.nlink) {
            f |= DARWIN_NOTE_LINK;

            // Darwin: also when another name of the file remains
            if (st.st_nlink < k.nlink)
              f |= DARWIN_NOTE_DELETE;
          } else {
            f |= DARWIN_NOTE_ATTRIB;
          }
        }

        if (ie->mask & IN_MOVE_SELF)
          f |= DARWIN_NOTE_RENAME;

        if (ie->mask & IN_DELETE_SELF)
          f |= DARWIN_NOTE_DELETE;

        // an entry of a directory
        if (ie->mask & (IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO)) {
          f |= DARWIN_NOTE_WRITE;

          if (ie->mask & IN_ISDIR && ie->mask & (IN_CREATE | IN_DELETE))
            f |= DARWIN_NOTE_LINK;
        }

        if (have) {
          k.size = st.st_size;
          k.nlink = st.st_nlink;
        }

        k.vnPending |= f & k.kev.fflags;
      }
    }
  }
}
#else
void Kqueues::readInotify(Queue &) {}
#endif

// The state of a file for EVFILT_READ and EVFILT_WRITE: 'on' when there is an
// event, with 'data' for the program.
void Kqueues::fileState(Knote &k, bool &on, int64_t &data) {
  const bool rd = k.kev.filter == F_READ;
  const int fd = (int)k.kev.ident;

  if (rd) {
    struct stat st;
    off_t pos = lseek(fd, 0, SEEK_CUR);
    bool have = fstat(fd, &st) == 0;
    data = have && pos >= 0 ? (int64_t)st.st_size - pos : 0;
    on = data > 0;

    if (have) {
#ifdef __APPLE__
      const timespec &t = st.st_mtimespec;
#else
      const timespec &t = st.st_mtim;
#endif
      k.fresh |= st.st_size != k.size || t.tv_sec != k.modified.tv_sec ||
                 t.tv_nsec != k.modified.tv_nsec;
      k.size = st.st_size;
      k.modified = t;
    }
  } else {
    data = 1;
    on = true;
  }
}

// That of the read end of a pipe or socket, from the result of poll. 'eof' when
// the other end is closed.
void Kqueues::readState(Knote &k, short revents, bool &on, bool &eof,
                        int64_t &data) {
  const int fd = (int)k.kev.ident;

  on = revents & (POLLIN | POLLHUP | POLLERR
#ifdef POLLRDHUP
                  | POLLRDHUP
#endif
                 );
  eof = revents & (POLLHUP
#ifdef POLLRDHUP
                   | POLLRDHUP
#endif
                  );

  // The write end of a pipe without readers: Linux reports POLLERR for it.
  if (k.kind == Kind::PIPE && (revents & POLLERR))
    eof = true;

  if (k.kind == Kind::LISTEN) {
    data = on ? std::max<int64_t>(backlog(fd), 1) : 0;
    eof = false;
  } else {
    int avail = 0;
    data = ioctl(fd, FIONREAD, &avail) == 0 ? avail : 0;
  }

  // another reader
  k.settling = k.kind == Kind::PIPE && k.clear() && data > 0;
}

// That of the write end.
void Kqueues::writeState(Knote &k, short revents, bool &on, bool &eof,
                         int64_t &data) {
  on = revents & (POLLOUT | POLLHUP | POLLERR);
  eof = revents & (POLLHUP | POLLERR);
  data = 1;
#ifdef __linux__
  const int fd = (int)k.kev.ident;
  int used = 0;

  if (k.kind == Kind::PIPE) {
    int size = fcntl(fd, F_GETPIPE_SZ);

    if (size > 0 && ioctl(fd, FIONREAD, &used) == 0)
      data = size - used;
  } else if (k.kind == Kind::SOCKET) {
    int size = 0;
    socklen_t len = sizeof size;

    if (getsockopt(fd, SOL_SOCKET, SO_SNDBUF, &size, &len) == 0 &&
        ioctl(fd, SIOCOUTQ, &used) == 0) {
      data = std::max(size - used, 0);
    }
  }

  k.settling = k.noSpaceEdge && revents & POLLOUT && used > 0 &&
               (k.clear() || k.kev.fflags & DARWIN_NOTE_LOWAT);

  if (k.sent && used == 0) {
    k.sent = false;
    k.fresh = true;
  }
#endif
  if (eof)
    data = 0;
}

// EVFILT_READ and EVFILT_WRITE.
bool Kqueues::readyTransfer(Knote &k, short revents, KEvent &e) {
  const bool rd = k.kev.filter == F_READ;
  bool on = false, eof = false;
  int64_t data = 0;

  if (k.kind == Kind::FILE)
    fileState(k, on, data);
  else if (rd)
    readState(k, revents, on, eof, data);
  else
    writeState(k, revents, on, eof, data);

  if (on && !eof && k.kev.fflags & DARWIN_NOTE_LOWAT && data < k.kev.data)
    on = false;

  const bool edge = k.fresh || !k.watched;
  // a new edge waits in the EdgeSet, as it was read before the poll
  k.fresh = false;

  if (!on) {
    k.lastData = 0;
    return false;
  }

  // EV_CLEAR: only a new state. Darwin wakes the knotes of a pipe on every
  // read and write, so any other count is new there. Space that Linux gives
  // no edge for shows as a count that grew.
  if (k.clear()) {
    const bool other = k.kind == Kind::PIPE
                           ? data != k.lastData
                           : k.noSpaceEdge && data > k.lastData;
    const bool more = data > k.lastData;
    k.lastData = data;

    if (!edge && !other)
      return false;

    // Linux can report the end of a connection with a second edge. Darwin
    // reports it again only for a further change: an error, or the end of the
    // other direction.
    if (eof && k.stream) {
      const short how = revents & (POLLHUP | POLLERR);

      if (k.ended && !more && !(how & ~k.endHow))
        return false;

      k.ended = true;
      k.endHow = how;
    }
  }

  // fflags stays 0: SO_ERROR would clear the error of the socket on the host
  // before the program reads it.
  if (eof)
    e.flags |= DARWIN_EV_EOF;

  e.data = data;
  return true;
}

// EVFILT_PROC.
bool Kqueues::readyProcess(Knote &k, KEvent &e) {
  int pid = (int)k.kev.ident;
  bool gone = false;
  int status = 0;
#ifdef __linux__
  if (k.pidfd >= 0) {
    pollfd p = {k.pidfd, POLLIN, 0};
    gone = poll(&p, 1, 0) > 0;
  }
#endif
  siginfo_t si;
  memset(&si, 0, sizeof si);
  bool child = waitid(P_PID, (id_t)pid, &si, WEXITED | WNOHANG | WNOWAIT) == 0;

  if (child && si.si_pid == pid) {
    gone = true;

    if (si.si_code == CLD_EXITED) {
      status = (si.si_status & 0xff) << 8;
    } else {
      int d = Signals::fromHost(si.si_status);
      status = (d ? d : si.si_status) | (si.si_code == CLD_DUMPED ? 0x80 : 0);
    }
  } else if (!child && k.pidfd < 0 && kill(pid, 0) != 0 && errno == ESRCH) {
    gone = true;
  }

  if (!gone)
    return false;

  e.flags |= DARWIN_EV_EOF | DARWIN_EV_ONESHOT | DARWIN_EV_CLEAR;
  e.fflags = k.kev.fflags & (DARWIN_NOTE_EXIT | DARWIN_NOTE_EXIT_STATUS);
  e.data = k.kev.fflags & DARWIN_NOTE_EXIT_STATUS ? status : 0;
  return true;
}

// EVFILT_TIMER.
bool Kqueues::readyTimer(Knote &k, KEvent &e) {
  double t = mono();

  if (t < k.next)
    return false;

  int64_t n = 1;

  if (k.period > 0) {
    n += (int64_t)((t - k.next) / k.period);
    k.next += n * k.period;
  } else {
    k.next = HUGE_VAL;
  }

  e.flags |= DARWIN_EV_CLEAR |
             (k.kev.fflags & DARWIN_NOTE_ABSOLUTE ? DARWIN_EV_ONESHOT : 0);
  e.data = n;
  return true;
}

// Whether knote 'k' has an event now; 'e' gets it. 'revents' is the result of
// poll for a descriptor of a pipe or socket.
bool Kqueues::ready(Queue &q, Knote &k, short revents, KEvent &e) {
  (void)q;
  e = k.kev;
  e.fflags = 0;
  e.data = 0;

  switch (k.kev.filter) {
  case F_READ:
  case F_WRITE:
    return readyTransfer(k, revents, e);

  case F_VNODE:
    if (!k.vnPending)
      return false;

    e.fflags = k.vnPending;

    if (k.kev.flags & DARWIN_EV_CLEAR)
      k.vnPending = 0;

    return true;

  case F_PROC:
    return readyProcess(k, e);

  case F_SIGNAL: {
    uint64_t c = sigCount[k.kev.ident].load();

    if (c == k.sigSeen)
      return false;

    e.flags |= DARWIN_EV_CLEAR;
    e.data = (int64_t)(c - k.sigSeen);
    k.sigSeen = c;
    return true;
  }

  case F_TIMER:
    return readyTimer(k, e);

  case F_USER:
    if (!k.triggered)
      return false;

    e.fflags = k.kev.fflags;

    if (k.kev.flags & DARWIN_EV_CLEAR)
      k.triggered = false;

    return true;
  }

  return false;
}

// The events of queue 'q' that are there now, at most 'max' of them, appended
// to 'out'.
size_t Kqueues::collect(Queue &q, std::vector<KEvent> &out, size_t max) {
  readInotify(q);

  for (int f = 0; f < 2; f++) {
    q.edges[f].take([&](int fd) {
      auto it = q.byFd[f].find(fd);

      if (it != q.byFd[f].end())
        it->second->fresh = true;
    });
  }

  std::vector<pollfd> pfds;
  std::vector<size_t> slot(q.notes.size(), (size_t)-1);

  for (size_t i = 0; i < q.notes.size(); i++) {
    Knote &k = *q.notes[i];

    if (!k.disabled && k.descriptor() && k.kind != Kind::FILE && k.look()) {
      short ev = k.kev.filter == F_READ ? POLLIN : POLLOUT;
#ifdef POLLRDHUP
      if (k.kev.filter == F_READ && k.kind == Kind::SOCKET)
        ev |= POLLRDHUP;
#endif
      slot[i] = pfds.size();
      pfds.push_back(pollfd{(int)k.kev.ident, ev, 0});
    }
  }

  if (!pfds.empty())
    poll(pfds.data(), pfds.size(), 0);

  // an edge that was read above and that another waiting thread needs, too
  bool others = false;

  for (size_t i = 0; i < q.notes.size(); i++) {
    Knote &k = *q.notes[i];
    KEvent e;

    if (k.disabled || (k.descriptor() && !k.look()))
      continue;

    const bool edge = k.descriptor() && k.fresh;

    if (out.size() >= max) {
      others |= edge;
      continue;
    }

    if (!ready(q, k, slot[i] != (size_t)-1 ? pfds[slot[i]].revents : 0, e))
      continue;

    others |= edge && !(k.kev.flags & (DARWIN_EV_CLEAR | DARWIN_EV_ONESHOT |
                                       DARWIN_EV_DISPATCH));
    out.push_back(e);
    k.reported = true;

    // EVFILT_PROC at the exit, a timer with NOTE_ABSOLUTE
    if ((k.kev.flags | e.flags) & DARWIN_EV_ONESHOT)
      k.dead = true;
    else if (k.kev.flags & DARWIN_EV_DISPATCH)
      k.disabled = true;
  }

  for (size_t i = 0; i < q.notes.size(); i++) {
    if (q.notes[i]->dead) {
      detach(q, *q.notes[i]);
      q.notes.erase(q.notes.begin() + i);
      i--;
    }
  }

  // With more events than room, every knote gets its turn.
  std::stable_partition(
      q.notes.begin(), q.notes.end(),
      [](const std::unique_ptr<Knote> &k) { return !k->reported; });

  for (auto &k : q.notes)
    k->reported = false;

  if (others)
    notify();

  return out.size();
}
