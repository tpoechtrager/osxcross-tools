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
#include "syscalls/syscalls.h"
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <mutex>
#include <netinet/in.h>
#include <poll.h>
#include <set>
#include <signal.h>
#include <string>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <unordered_map>
#ifdef __linux__
#include <linux/sockios.h>
#include <sys/epoll.h>
#include <sys/inotify.h>
#include <sys/syscall.h>
#else
#include <sys/event.h>
#endif
#ifdef __APPLE__
#include <libproc.h>
#endif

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

namespace {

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

const int SignalCount = 32;
std::atomic<uint64_t> sigCount[SignalCount];
// a handler of the host counted a signal; the timer thread calls notifyNoted
std::atomic<bool> sigNoted{false};
// changes with every signal and notify: a waiter that saw it change rescans
std::atomic<uint64_t> generation{0};

std::mutex waitMu;
// the write ends of the pipes of the threads that wait in kevent
std::set<int> waiters;

// The pipe that ends the poll of one thread.
struct WakePipe {
  int fd[2] = {-1, -1};

  ~WakePipe();
  bool open();
  void drop();
};

std::set<WakePipe *> wakePipes; // of all threads; waitMu protects it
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

double clockOf(clockid_t id) {
  timespec ts;
  clock_gettime(id, &ts);
  return ts.tv_sec + ts.tv_nsec / 1e9;
}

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

// The number of connections that wait on the socket FD, 0 where the host does
// not tell, or -1 if it does not listen.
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

  // The first edge follows at once if FD is ready. False: the host has no
  // memory or descriptor for it.
  bool add(int fd);
  void remove(int fd);
  // Calls EDGE with every descriptor that had an edge since the last call.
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

} // namespace

struct Kqueues::Knote {
  // ident, filter, the flags of EV_ADD, the fflags and data of the filter,
  // udata, ext
  KEvent kev;
  bool disabled = false;
  bool dead = false; // reported with EV_ONESHOT: removed after the scan
  // in this scan: moved behind the others, as Darwin queues it again
  bool reported = false;
  Kind kind = Kind::OTHER;

  // EVFILT_READ and EVFILT_WRITE

  // an edge or a change of the knote since the last look
  bool fresh = true;
  // in the EdgeSet; without it, every look counts as an edge
  bool watched = false;
  int64_t lastData = -1; // EV_CLEAR: the data of the last look
  // the host gives an edge for free space only if there was none (Linux: pipes,
  // TCP)
  bool noSpaceEdge = false;
  // noSpaceEdge: the program wrote, and the reader has not yet taken all of it
  bool sent = false;
  bool settling = false;      // the data can change without an edge
  timespec modified = {0, 0}; // a file: the last change that was seen

  bool clear() const { return kev.flags & DARWIN_EV_CLEAR; }

  bool descriptor() const {
    return kev.filter == F_READ || kev.filter == F_WRITE;
  }

  // Whether a descriptor can have an event. False saves the system calls of
  // ready().
  bool look() const {
    return !clear() || kind == Kind::FILE || fresh || !watched || sent ||
           settling;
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
  std::unordered_map<int, Knote *> byFd[2]; // the knotes in EDGES
  // by inode: the knotes with noSpaceEdge and EV_CLEAR
  std::unordered_multimap<uint64_t, Knote *> senders;
};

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

// The current file of the descriptor of K joins the edges of Q.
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

// A new knote: check the identifier and start watching it. Returns an errno of
// Darwin.
int Kqueues::attach(Queue &q, Knote &k) {
  KEvent &e = k.kev;

  switch (e.filter) {
  case F_READ:
  case F_WRITE:
  case F_VNODE: {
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

    if (e.filter != F_VNODE) {
#ifdef __linux__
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

      if (k.kind == Kind::FILE)
        k.watched = true; // ready() compares the size and time
      else
        watch(q, k);

      return 0;
    }

    if (!S_ISREG(st.st_mode) && !S_ISDIR(st.st_mode) && !S_ISLNK(st.st_mode))
      return darwin::INVALID_ARGUMENT;

    k.size = st.st_size;
    k.nlink = st.st_nlink;
    k.mode = st.st_mode;
    k.uid = st.st_uid;
    k.gid = st.st_gid;
#ifdef __linux__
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

  case F_PROC: {
    if (e.ident > 0x7fffffff || (int)e.ident <= 0 ||
        (kill((int)e.ident, 0) != 0 && errno == ESRCH)) {
      return darwin::NO_PROCESS;
    }

#ifdef __linux__
    k.pidfd = pidfdOpen((int)e.ident);
#endif
    return 0;
  }

  case F_SIGNAL:
    if (e.ident >= (uint64_t)SignalCount)
      return darwin::INVALID_ARGUMENT;

    k.sigSeen = sigCount[e.ident].load();
    m.signals().watchSignal((int)e.ident);
    return 0;

  case F_TIMER: {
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
    k->fresh = true; // Darwin reports data that is still there again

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

// Whether knote K has an event now; E gets it. REVENTS is the result of poll
// for a descriptor of a pipe or socket.
bool Kqueues::ready(Queue &q, Knote &k, short revents, KEvent &e) {
  (void)q;
  e = k.kev;
  e.fflags = 0;
  e.data = 0;
  int fd = (int)k.kev.ident;

  switch (k.kev.filter) {
  case F_READ:
  case F_WRITE: {
    bool rd = k.kev.filter == F_READ, on = false, eof = false;
    int64_t data = 0;

    if (k.kind == Kind::FILE) {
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
    } else if (rd) {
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
    } else {
      on = revents & (POLLOUT | POLLHUP | POLLERR);
      eof = revents & (POLLHUP | POLLERR);
      data = 1;
#ifdef __linux__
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
      k.lastData = data;

      if (!edge && !other)
        return false;
    }

    // fflags stays 0: SO_ERROR would clear the error of the socket on the host
    // before the program reads it.
    if (eof)
      e.flags |= DARWIN_EV_EOF;

    e.data = data;
    return true;
  }

  case F_VNODE:
    if (!k.vnPending)
      return false;

    e.fflags = k.vnPending;

    if (k.kev.flags & DARWIN_EV_CLEAR)
      k.vnPending = 0;

    return true;

  case F_PROC: {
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
    bool child =
        waitid(P_PID, (id_t)pid, &si, WEXITED | WNOHANG | WNOWAIT) == 0;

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

  case F_SIGNAL: {
    uint64_t c = sigCount[k.kev.ident].load();

    if (c == k.sigSeen)
      return false;

    e.flags |= DARWIN_EV_CLEAR;
    e.data = (int64_t)(c - k.sigSeen);
    k.sigSeen = c;
    return true;
  }

  case F_TIMER: {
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

// The events of queue Q that are there now, at most MAX of them.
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

  if (changesMade) { // the same call, before it was deferred
    changesMade = false;
    nch = 0;
  }

  for (int64_t i = 0; i < nch; i++) {
    KEvent ch;

    if (!mem.read(a[1] + (uint64_t)i * sizeof ch, &ch, sizeof ch))
      return -darwin::BAD_ADDRESS;

    int err = apply(*q, ch);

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

    for (auto &kp : q->notes) {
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

    for (const EdgeSet &s : q->edges)
      if (s.fd() >= 0)
        pfds.push_back(pollfd{s.fd(), POLLIN, 0});

    if (q->inotifyFd >= 0)
      pfds.push_back(pollfd{q->inotifyFd, POLLIN, 0});

    bool registered = wakePipe.open();

    if (registered) {
      pfds.push_back(pollfd{wakePipe.fd[0], POLLIN, 0});
      std::lock_guard<std::mutex> l(waitMu);
      waiters.insert(wakePipe.fd[1]);
    }

    double left = wake - t;
    int ms =
        left >= 2e6 ? 2000000000 : (int)std::ceil(std::max(left, 0.0) * 1000);

    if (slow)
      ms = std::min(ms, 10);

    if (settling) {
      ms = std::min(ms, pause);
      pause = std::min(pause * 2, 50);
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
