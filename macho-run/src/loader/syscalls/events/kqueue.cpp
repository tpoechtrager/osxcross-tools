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
//
// The loader keeps the knotes of every kqueue itself. A kqueue is the read end
// of a host pipe, so that close, dup2 and fork find a descriptor; nothing is
// ever written to it. kevent applies the changes, then checks every enabled
// knote: poll for pipes, sockets and terminals, the offset and size for files,
// inotify for EVFILT_VNODE (Linux), a pidfd or waitid for EVFILT_PROC, the
// program's clocks for EVFILT_TIMER and the count of signals sent to the
// process for EVFILT_SIGNAL. A wait is one host poll over all of these, plus a
// pipe of the waiting thread that notify() writes to (EVFILT_USER triggers,
// signals, changes from other threads).
//
// Pipes, sockets and terminals are in edge-triggered sets of the host
// (EdgeSet). An edge ends a wait and tells EV_CLEAR that something arrived,
// also when the program has read in between and the byte count is the same.
// poll then says what is there now. Darwin also reports space that a peer frees
// in a pipe or TCP socket that was not full; Linux gives no edge for it. So
// wrote() marks the knote, and a wait looks again after a while as long as
// bytes are on the way.
//
// The runtime converts struct kevent and struct kevent_qos_s to kevent64_s
// (KEvent) and back. A signal that the thread takes ends a wait with EINTR
// (blockingCall).
#include "syscalls/events/kqueue.h"
#include "core/machine.h"
#include "core/scheduler.h"
#include "guest/darwin-errors.h"
#include "signals/signals.h"
#include "support/own-descriptors.h"
#include "syscalls/blocking.h"
#include "syscalls/events/knote.h"
#include "syscalls/events/wake-pipe.h"
#include "syscalls/syscalls.h"
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <ctime>
#include <fcntl.h>
#include <poll.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace events;

namespace {

double clockOf(clockid_t id) {
  timespec ts;
  clock_gettime(id, &ts);
  return ts.tv_sec + ts.tv_nsec / 1e9;
}

// The timeout of one poll in milliseconds: at most 'left' seconds, less where
// only another look finds an event.
int waitTime(double left, bool slow, bool settling, int &pause) {
  int ms =
      left >= 2e6 ? 2000000000 : (int)std::ceil(std::max(left, 0.0) * 1000);

  if (slow)
    ms = std::min(ms, 10);

  if (settling) {
    ms = std::min(ms, pause);
    pause = std::min(pause * 2, 50);
  }

  return ms;
}

} // namespace

Kqueues::Kqueues(Machine &m, Syscalls &calls) : m(m), calls(calls) {}

Kqueues::~Kqueues() {
  for (auto &q : queues) {
    for (auto &k : q->notes)
      detach(*q, *k);

    if (q->inotifyFd >= 0)
      close(q->inotifyFd);

    close(q->wfd);
  }
}

double Kqueues::mono() const {
  return clockOf(CLOCK_MONOTONIC) + m.scheduler().virtualSkew();
}

double Kqueues::real() const {
  return clockOf(CLOCK_REALTIME) + m.scheduler().virtualSkew();
}

Kqueues::Queue *Kqueues::find(int fd) const {
  for (auto &q : queues)
    if (q->fd == fd)
      return q.get();

  return nullptr;
}

Kqueues::Queue *Kqueues::findId(uint64_t id) const {
  for (auto &q : queues)
    if (q->id == id)
      return q.get();

  return nullptr;
}

bool Kqueues::isKqueue(int fd) const { return find(fd) != nullptr; }

void Kqueues::closed(int fd) {
  for (size_t i = 0; i < queues.size(); i++) {
    Queue &q = *queues[i];

    if (q.fd == fd) {
      for (auto &k : q.notes)
        detach(q, *k);

      if (q.inotifyFd >= 0)
        close(q.inotifyFd);

      close(q.wfd);
      queues.erase(queues.begin() + i);
      i--;
      continue;
    }

    for (size_t j = 0; j < q.notes.size(); j++) {
      Knote &k = *q.notes[j];

      if ((k.kev.filter == F_READ || k.kev.filter == F_WRITE ||
           k.kev.filter == F_VNODE) &&
          k.kev.ident == (uint64_t)fd) {
        detach(q, k);
        q.notes.erase(q.notes.begin() + j);
        j--;
      }
    }
  }
}

void Kqueues::forkChild() {
  for (auto &q : queues) {
    // not detach: inotify_rm_watch would remove the watch of the parent, too
    for (auto &k : q->notes)
      if (k->pidfd >= 0)
        close(k->pidfd);

    if (q->inotifyFd >= 0)
      close(q->inotifyFd);

    close(q->wfd);
    close(q->fd);
    // a pipe: nothing is noted for it as a socket or directory
    calls.descriptors.remove(q->fd);

    for (EdgeSet &s : q->edges)
      s.forkChild();
  }

  queues.clear();

  // The pipes are shared with the parent, also that of this thread. The other
  // threads do not exist here.
  std::lock_guard<std::mutex> l(waitMu);

  for (WakePipe *p : wakePipes)
    p->drop();

  wakePipes.clear();
}

// kqueue()
int64_t Kqueues::create() {
  int p[2];

  if (pipe(p) != 0)
    return -processError(errno);

  for (int fd : p)
    fcntl(fd, F_SETFD, FD_CLOEXEC);

  p[1] = loaderFd(p[1]); // p[0] is the kqueue of the program
  std::unique_ptr<Queue> q(new Queue);
  q->fd = p[0];
  q->wfd = p[1];
  q->id = nextId++;
  queues.push_back(std::move(q));
  calls.descriptors.add(p[0], true); // Darwin's kqueue has FD_CLOEXEC
  return p[0];
}

void Kqueues::replacing(int fd, bool failed) {
  for (auto &q : queues) {
    for (auto &k : q->notes) {
      if (k->descriptor() && k->kind != Kind::FILE &&
          k->kev.ident == (uint64_t)fd) {
        if (failed)
          watch(*q, *k);
        else
          unwatch(*q, *k);
      }
    }
  }
}

void Kqueues::wrote(int fd) {
  bool wake = false, known = false;
  struct stat st;

  for (auto &q : queues) {
    if (q->senders.empty())
      continue;

    if (!known && fstat(fd, &st) != 0)
      return;

    known = true;
    auto range = q->senders.equal_range(st.st_ino);

    for (auto it = range.first; it != range.second; ++it) {
      // a wait that has seen it looks again without a notify
      wake |= !it->second->sent;
      it->second->sent = true;
    }
  }

  if (wake)
    notify();
}

// Applies the change list of the program. The entries with an error or with
// EV_RECEIPT go to 'out'. Returns 0 or -errno.
int64_t Kqueues::applyChanges(Queue &q, uint64_t changes, int64_t nch,
                              int64_t nev, std::vector<KEvent> &out) {
  Memory &mem = m.mem();

  for (int64_t i = 0; i < nch; i++) {
    KEvent ch;

    if (!mem.read(changes + (uint64_t)i * sizeof ch, &ch, sizeof ch))
      return -darwin::BAD_ADDRESS;

    int err = apply(q, ch);

    if (err || ch.flags & DARWIN_EV_RECEIPT) {
      if ((int64_t)out.size() < nev) {
        ch.flags |= DARWIN_EV_ERROR;
        ch.data = err;
        out.push_back(ch);
      } else if (err) {
        return -err;
      }
    }
  }

  return 0;
}

// What a wait polls, the edges and the inotify and pid descriptors, goes to
// 'pfds'. 'wake' gets the next expiry of a timer if that is earlier. 'slow' and
// 'settling' tell of knotes for which there is no host event.
void Kqueues::waitList(Queue &q, std::vector<pollfd> &pfds, double &wake,
                       bool &slow, bool &settling) {
  for (auto &kp : q.notes) {
    Knote &k = *kp;

    if (k.disabled)
      continue;

    if (k.descriptor()) {
      settling |= k.settling;
      // a file grows: no host event
      slow |= k.kind == Kind::FILE ? k.kev.filter == F_READ : !k.watched;
    } else if (k.kev.filter == F_TIMER) {
      wake = std::min(wake, k.next);
    } else if (k.kev.filter == F_PROC) {
      if (k.pidfd >= 0)
        pfds.push_back(pollfd{k.pidfd, POLLIN, 0});
      else
        slow = true;
    }
  }

  for (const EdgeSet &s : q.edges)
    if (s.fd() >= 0)
      pfds.push_back(pollfd{s.fd(), POLLIN, 0});

  if (q.inotifyFd >= 0)
    pfds.push_back(pollfd{q.inotifyFd, POLLIN, 0});
}

// Waits until one of 'pfds' or the pipe of this thread is ready, at most 'ms'
// milliseconds; 'gen' is the generation from before the scan of the knotes.
// Returns the result of a signal that ended the wait, or 0.
int64_t Kqueues::waitForHost(std::vector<pollfd> &pfds, int ms, uint64_t gen) {
  bool registered = wakePipe.open();

  if (registered) {
    pfds.push_back(pollfd{wakePipe.fd[0], POLLIN, 0});
    std::lock_guard<std::mutex> l(waitMu);
    waiters.insert(wakePipe.fd[1]);
  }

  // A notify() between the scan and the registration went to nobody: scan
  // again instead.
  int n = 0;
  int64_t interrupted =
      generation.load() != gen ? 0 : blockingCall(m, false, n, [&] {
        return ::poll(pfds.data(), pfds.size(), ms);
      });

  if (registered) {
    {
      std::lock_guard<std::mutex> l(waitMu);
      waiters.erase(wakePipe.fd[1]);
    }

    char buf[64];

    while (read(wakePipe.fd[0], buf, sizeof buf) > 0) {
    }
  }

  return interrupted;
}

// a: kq, changes, nchanges, events, nevents, flags, timeout in ns (negative:
// none), 1 for kevent or 2 for kevent64. Records are KEvent.
int64_t Kqueues::kevent(const uint64_t *a) {
  Memory &mem = m.mem();
  int fd = (int)(int32_t)a[0];
  int64_t nch = (int64_t)a[2], nev = (int64_t)(int32_t)a[4];
  uint32_t flags = (uint32_t)a[5];
  int64_t timeout = (int64_t)a[6];
  Queue *q = find(fd);

  if (!q)
    return -darwin::BAD_DESCRIPTOR;

  if (nev < 0)
    nev = 0;

  int flavor = (int)a[7];

  if (!q->flavor)
    q->flavor = flavor;
  else if (q->flavor != flavor)
    return -darwin::INVALID_ARGUMENT;

  if (nch < 0 || nch > 1 << 20 || nev > 1 << 20)
    return -darwin::INVALID_ARGUMENT;

  std::vector<KEvent> out;

  // The same call, before it was deferred. No other green thread runs before
  // its worker clears this (Scheduler::makeDeferredCall).
  if (changesMade) {
    changesMade = false;
    nch = 0;
  }

  if (int64_t r = applyChanges(*q, a[1], nch, nev, out))
    return r;

  if (nev == 0) // only changes: no wait
    return 0;

  uint64_t id = q->id;
  double until = timeout < 0 ? HUGE_VAL : mono() + timeout / 1e9;
  int pause = 1; // ms until the next look while a knote is settling

  for (;;) {
    uint64_t gen = generation.load();
    q = findId(id);

    if (!q)
      return -darwin::BAD_DESCRIPTOR;

    // KEVENT_FLAG_ERROR_EVENTS: only the errors of the changes
    if (out.empty() && !(flags & 2))
      collect(*q, out, (size_t)nev);

    if (!out.empty()) {
      if (!mem.store(a[3], out.data(), out.size() * sizeof(KEvent)))
        return -darwin::BAD_ADDRESS;

      // A signal that the kqueue counts also runs its handler, before the call
      // returns (the event is not lost).
      m.signals().takesSignal(m.scheduler().currentId());
      return (int64_t)out.size();
    }

    double t = mono();

    if (timeout == 0 || t >= until || (flags & 1)) // KEVENT_FLAG_IMMEDIATE
      return 0;

    if (calls.cooperative()) {
      changesMade = true;
      calls.defer();
    }

    // Wait for the edges, the inotify and pid descriptors, and the pipe of this
    // thread.
    double wake = until;
    bool slow = false, settling = false;
    std::vector<pollfd> pfds;
    waitList(*q, pfds, wake, slow, settling);

    const int ms = waitTime(wake - t, slow, settling, pause);
    const int64_t interrupted = waitForHost(pfds, ms, gen);

    if (interrupted) {
      q = findId(id);

      if (!q)
        return -darwin::BAD_DESCRIPTOR;

      // A signal that the kqueue counts gives an event instead (the handler
      // runs and kevent returns the event).
      if (!(flags & 2))
        collect(*q, out, (size_t)nev);

      if (out.empty())
        return interrupted;
    }
  }
}

int64_t Kqueues::call(uint64_t op, uint64_t block) {
  if (op == 0)
    return create();

  uint64_t a[8];

  if (!m.mem().read(block, a, sizeof a))
    return -darwin::BAD_ADDRESS;

  return op == 1 ? kevent(a) : -darwin::INVALID_ARGUMENT;
}
