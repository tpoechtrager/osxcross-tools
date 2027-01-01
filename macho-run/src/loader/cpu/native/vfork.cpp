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

// vfork of a native program: the child keeps the shared mappings of the parent,
// so nothing is copied, and the calling thread of the parent waits until the
// child has started another program or has ended. Everything else in the two
// new processes is a copy, as after fork (fork.cpp).
//
// Both processes must have the same mappings: the child may use memory that
// another thread of the parent has mapped, and an allocator that maps memory in
// the child leaves the address in the memory of the parent. Only the parent
// changes mappings. The child sends it such system calls over a socket, the
// waiting thread runs them, and the child repeats the changes that the parent
// has made. The child gets its answer when the helper of the parent has applied
// the change. A counter in shared memory tells the child that other threads
// have made some.
#ifdef __linux__
#include "native.h"
#include "support/own-descriptors.h"
#include <algorithm>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/shm.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#ifndef SYS_pidfd_open
#define SYS_pidfd_open 434
#endif

namespace native {
enum { MAX_REGS = 34 };

struct NativeCpu::Request {
  enum Kind : uint32_t {
    CALL,
    RANGES,
    CHANGES,
    PROMOTE
  } kind; // Promote: address and size in REGS
  // the descriptor of the file to map comes with the message
  bool file;
  uint64_t regs[MAX_REGS];
};

// One change of the mappings, or the last message of an answer.
struct NativeCpu::Reply {
  bool last;

  // Region::shared, and whether the descriptor is a memfd with memory of the
  // program
  bool shared, memory;
  uint64_t op[4];

  uint32_t count; // the last message: the changes that the child has now
  // the call ended the program: the exit status, and the message in TEXT
  int failed;
  char text[256];
  uint64_t regs[MAX_REGS];
};

// FD: goes with the message unless it is -1.
static bool sendWithFd(int sock, const void *msg, size_t n, int fd) {
  iovec iov = {const_cast<void *>(msg), n};
  alignas(cmsghdr) char ctl[CMSG_SPACE(sizeof(int))] = {};
  msghdr mh = {};
  mh.msg_iov = &iov;
  mh.msg_iovlen = 1;

  if (fd >= 0) {
    mh.msg_control = ctl;
    mh.msg_controllen = sizeof ctl;
    cmsghdr *c = CMSG_FIRSTHDR(&mh);
    c->cmsg_level = SOL_SOCKET;
    c->cmsg_type = SCM_RIGHTS;
    c->cmsg_len = CMSG_LEN(sizeof(int));
    memcpy(CMSG_DATA(c), &fd, sizeof fd);
  }

  ssize_t r;

  while ((r = sendmsg(sock, &mh, MSG_NOSIGNAL)) < 0 && errno == EINTR) {
  }

  return r == (ssize_t)n;
}

// False: the other side has closed the socket.
static bool receiveWithFd(int sock, void *msg, size_t n, int &fd) {
  iovec iov = {msg, n};
  alignas(cmsghdr) char ctl[CMSG_SPACE(sizeof(int))];
  msghdr mh = {};
  mh.msg_iov = &iov;
  mh.msg_iovlen = 1;
  mh.msg_control = ctl;
  mh.msg_controllen = sizeof ctl;
  ssize_t r;
  fd = -1;

  while ((r = recvmsg(sock, &mh, MSG_CMSG_CLOEXEC)) < 0 && errno == EINTR) {
  }

  cmsghdr *c = r < 0 ? nullptr : CMSG_FIRSTHDR(&mh);

  if (c && c->cmsg_type == SCM_RIGHTS)
    memcpy(&fd, CMSG_DATA(c), sizeof fd);

  // a message of another length is none, and neither is its descriptor
  if (r != (ssize_t)n || mh.msg_flags & MSG_TRUNC) {
    if (fd >= 0)
      close(fd);

    fd = -1;
    return false;
  }

  if (fd >= 0)
    fd = loaderFd(fd);

  return true;
}

// ---- The parent ----

// The parent needs a pidfd to wait for the end of the new helper. A child of
// vfork copies: its mappings belong to its parent.
bool NativeCpu::canVfork() const {
  static const bool Pidfds = [] {
    LoaderFdLimit raised;
    int fd = (int)syscall(SYS_pidfd_open, getpid(), 0);

    if (fd >= 0)
      close(fd);

    return fd >= 0;
  }();
  return Pidfds && !isVforkChild();
}

pid_t NativeCpu::vforkProcess(const std::function<pid_t()> &hostFork) {
  Vfork v;
  int sv[2];
  {
    LoaderFdLimit raised;

    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv) != 0) {
      errno = EAGAIN;
      return -1;
    }

    v.sock = loaderFd(sv[0]);
    v.childSock = loaderFd(sv[1]);
  }

  void *p = mmap(nullptr, sizeof *v.count, PROT_READ | PROT_WRITE,
                 MAP_SHARED | MAP_ANONYMOUS, -1, 0);
  pid_t r = -1;
  int e = ENOMEM;

  if (p != MAP_FAILED) {
    v.count = static_cast<uint32_t *>(p);
    r = copyProcess(hostFork, &v);
    e = errno;

    if (r == 0)
      return 0; // joinParent has taken over

    munmap(p, sizeof *v.count);
  }

  close(v.sock);

  if (v.childSock >= 0)
    close(v.childSock);

  errno = e;
  return r;
}

// The helper gets the operations DONE: note those that a child of vfork has to
// repeat.
void NativeCpu::noteChanges(const std::vector<Op> &done) {
  for (const Op &o : done) {
    if (o.kind != MAP_SHARED_PAGES && o.kind != MAP_PRIVATE_PAGES &&
        o.kind != MAP_SHM && o.kind != MappingOp::PROTECT &&
        o.kind != MappingOp::UNMAP) {
      continue;
    }

    for (Vfork *v : vforks) {
      Op n = o;

      // A descriptor without a Backing is ours or the program's: the child asks
      // later, when it may be closed. Closing this duplicate drops the fcntl
      // locks on the file, but only while a child of vfork is about.
      if (o.owned || (o.fd >= 0 && !o.mem)) {
        LoaderFdLimit raised;
        n.fd = fcntl(o.fd, F_DUPFD_CLOEXEC, fdBase());
        n.owned = true;
      }

      v->changes.push_back(n);
      __atomic_add_fetch(v->count, 1, __ATOMIC_RELEASE);
    }
  }
}

// The calling thread of the parent, until the child has closed its end of the
// socket: by exec, or when it ended.
void NativeCpu::serveVfork(Channel &ch, Vfork &v) {
  close(v.childSock);
  v.childSock = -1;
  vforks.push_back(&v);
  watchProgram();

  for (bool more = true; more && !ended;) {
    Request q;
    int fd;

    hostWait(true);
    more = receiveWithFd(v.sock, &q, sizeof q, fd);
    hostWait(false);

    if (more && !ended)
      more = answer(ch, v, q, fd);

    if (fd >= 0)
      close(fd);
  }

  // after an error the child may still wait for an answer, and this thread for
  // its end
  ::shutdown(v.sock, SHUT_RDWR);
  vforks.erase(std::find(vforks.begin(), vforks.end(), &v));

  for (Op &o : v.changes)
    if (o.owned && o.fd >= 0)
      close(o.fd);
}

// The program ends: its waiting threads do not wait for their children any
// longer.
void NativeCpu::wakeVforks() {
  for (Vfork *v : vforks)
    ::shutdown(v->sock, SHUT_RDWR);
}

// Sends the operations and waits until the helper has applied them, and those
// of other threads that the child gets with the answer (V.changes). Other
// threads of the parent can use the memory as soon as the child has its answer,
// and their accesses do not wait for the helper. False: the helper has ended,
// or the time is over.
bool NativeCpu::applyOps(Channel &ch, const Vfork &v) {
  // Without real threads the helper applies them before any other thread runs.
  if (!real || (ops.empty() && v.changes.empty())) {
    sendBlock(ch, false);
    return true;
  }

  const std::vector<uint64_t> regs = ch.regs;
  uint64_t kind = 0;
  ops.push_back({CONFIRM, 0, 0, 0, -1, false, nullptr, false});
  sendBlock(ch, false);
  const bool ok =
      recvBlock(ch, limitOf(ch), kind) == RECEIVED && kind == TRAP_APPLIED;
  ch.regs = regs;
  return ok;
}

bool NativeCpu::answer(Channel &ch, Vfork &v, const Request &q, int fd) {
  Reply last = {};
  int ranges = -1;
  last.last = true;

  // another thread copies the memory for a fork, or has suspended this one
  while (real && ch.held() && !ended)
    ch.stateCv.wait(*currentLock);

  if (q.kind == Request::CALL) {
    ch.own = ch.regs; // what other threads of the parent see
    std::copy(q.regs, q.regs + slots->nregs, ch.regs.begin());

    try {
      handler->callOfChild(q.file ? fd : -1);
    } catch (std::exception &e) {
      Fail *f = dynamic_cast<Fail *>(&e);
      last.failed = f ? f->code : (int)EXIT_INTERNAL;
      snprintf(last.text, sizeof last.text, "%s", e.what());
    }

    std::copy(ch.regs.begin(), ch.regs.end(), last.regs);
    ch.regs = ch.own;
    ch.own.clear();
  } else if (q.kind == Request::PROMOTE) {
    promote(q.regs[0], q.regs[1]);
    promoteLazy(q.regs[0], q.regs[1]);
  } else if (q.kind == Request::RANGES) {
    std::vector<uint64_t> words = handler->saveRanges();
    size_t n = words.size() * sizeof(uint64_t);
    FileSizeLimit raisedSize;
    LoaderFdLimit raised;
    ranges = loaderFd(memfd_create("macho-run-ranges", MFD_CLOEXEC));

    if (ranges >= 0 && pwrite(ranges, words.data(), n, 0) != (ssize_t)n) {
      close(ranges);
      ranges = -1;
    }
  }

  if (!applyOps(ch, v)) {
    if (ranges >= 0)
      close(ranges);

    return false; // the next receive on the channel reports why
  }

  std::vector<Op> changes;
  changes.swap(v.changes);
  last.count = __atomic_load_n(v.count, __ATOMIC_ACQUIRE);

  // Without the lock: a child that is stopped does not read, and the other
  // threads must go on.
  hostWait(true);
  bool ok = true;

  for (Op &o : changes) {
    Reply r = {};
    r.shared = o.shared;
    r.memory = o.mem != nullptr;
    const uint64_t op[4] = {o.kind, o.addr, o.size, o.prot};
    std::copy(op, op + 4, r.op);

    // noteChanges could not duplicate the descriptor: the child would lack
    // the mapping, so its call fails.
    if ((o.kind == MAP_SHARED_PAGES || o.kind == MAP_PRIVATE_PAGES) &&
        o.fd < 0) {
      last.failed = (int)EXIT_INTERNAL;
      snprintf(last.text, sizeof last.text,
               "no descriptor left to map a file in the child of a vfork");
    }

    ok = ok && sendWithFd(v.sock, &r, sizeof r, o.fd);

    if (o.owned && o.fd >= 0)
      close(o.fd);
  }

  ok = ok && sendWithFd(v.sock, &last, sizeof last, ranges);

  if (ranges >= 0)
    close(ranges);

  hostWait(false);
  return ok;
}

// ---- The child ----

void NativeCpu::joinParent(Vfork &v) {
  close(v.sock);
  parent.sock = v.childSock;
  parent.count = v.count;
  parent.seen = 0;
  arenas.clear(); // the parent gives out their free parts
}

// A fork in the child of vfork has made this process: it has memory of its own.
void NativeCpu::leaveParent() {
  if (parent.sock >= 0)
    close(parent.sock);

  munmap(parent.count, sizeof *parent.count);
  parent.sock = -1;
  parent.count = nullptr;
}

// Sends Q and takes over the changes of the mappings that come with the answer.
// RANGES: takes the descriptor of the answer. False: the parent has ended.
bool NativeCpu::askParent(Request &q, int fd, Reply &r, int *ranges) {
  LoaderFdLimit raised;
  q.file = fd >= 0;
  bool ok = parent.sock >= 0 && sendWithFd(parent.sock, &q, sizeof q, fd);

  while (ok) {
    int got;
    ok = receiveWithFd(parent.sock, &r, sizeof r, got);

    if (ok && r.last) {
      parent.seen = r.count;

      if (ranges)
        *ranges = got;

      return true;
    }

    if (ok) {
      Op o = {(MappingOp)r.op[0],
              r.op[1],
              r.op[2],
              r.op[3],
              got,
              true,
              nullptr,
              r.shared};

      if (r.memory && got >= 0) {
        o.mem = std::make_shared<Backing>();
        o.mem->fd = got;
        o.owned = false;
      }

      takeChange(o);
    }
  }

  if (parent.sock >= 0) {
    close(parent.sock);
    parent.sock = -1;
  }

  return false;
}

void NativeCpu::parentCall(int fd) {
  Request q = {};
  Reply r;
  q.kind = Request::CALL;
  std::copy(channel().regs.begin(), channel().regs.end(), q.regs);

  if (!askParent(q, fd, r, nullptr)) {
    throw Fail(EXIT_INTERNAL, "the parent of the vfork has ended, and the "
                              "child cannot change its mappings");
  }

  if (r.failed)
    throw Fail(r.failed, r.text);

  std::copy(r.regs, r.regs + slots->nregs, channel().regs.begin());
}

bool NativeCpu::parentRanges(std::vector<uint64_t> &words) {
  Request q = {};
  Reply r;
  int fd = -1;
  struct stat st;
  q.kind = Request::RANGES;

  if (!askParent(q, -1, r, &fd) || fd < 0)
    return false;

  bool ok = fstat(fd, &st) == 0;
  words.resize(ok ? (size_t)st.st_size / sizeof(uint64_t) : 0);
  ok = ok && pread(fd, words.data(), (size_t)st.st_size, 0) == st.st_size;
  close(fd);
  return ok;
}

// Takes over what other threads of the parent have mapped or unmapped. False
// when there was nothing.
bool NativeCpu::syncMemory() {
  if (parent.sock < 0 ||
      __atomic_load_n(parent.count, __ATOMIC_ACQUIRE) == parent.seen) {
    return false;
  }

  Request q = {};
  Reply r;
  q.kind = Request::CHANGES;
  return askParent(q, -1, r, nullptr);
}

// promote and promoteLazy in the parent, whose memory it is. False when the
// parent has ended.
bool NativeCpu::promoteInParent(uint64_t addr, uint64_t n) {
  Request q = {};
  Reply r;
  q.kind = Request::PROMOTE;
  q.regs[0] = addr;
  q.regs[1] = n;
  return askParent(q, -1, r, nullptr);
}

// The mappings of this process for [A, E). Unlike release(), this does not free
// the pages, which are the parent's.
void NativeCpu::dropLocal(uint64_t a, uint64_t e) {
  split(a);
  split(e);
  forgetFileback(a, e);
  forgetStubs(a, e);

  for (auto it = regions.lower_bound(a);
       it != regions.end() && it->first < e;) {
    if (it->second.local)
      munmap(it->second.local, it->second.end - it->second.start);

    it = regions.erase(it);
  }
}

void NativeCpu::takeChange(Op o) {
  const uint64_t end = o.addr + o.size;

  if (o.kind == MappingOp::PROTECT) {
    split(o.addr);
    split(end);

    for (auto it = regions.lower_bound(o.addr);
         it != regions.end() && it->first < end; ++it) {
      it->second.prot = (int)o.prot;
    }

    ops.push_back(o);
    return;
  }

  dropLocal(o.addr, end);

  if (o.kind == MappingOp::UNMAP) {
    ops.push_back(o);
    return;
  }

  Region r;
  r.start = o.addr;
  r.end = end;

  if (o.mem && reserves(o.size, (int)(o.prot & 0xff), o.shared)) {
    regions[r.start] = r;
    ops.push_back(o);
    return;
  }

  r.prot = (int)(o.prot & 0xff);
  r.file = !o.mem && o.kind != MAP_PRIVATE_PAGES;
  r.shared = o.shared;
  r.mem = o.mem;
  r.off = o.mem ? (o.prot >> 8) * PageSize : 0;
  void *p = MAP_FAILED;

  if (o.kind == MAP_SHM) {
    p = shmat((int)(o.prot >> 8), nullptr, 0);
    p = p == MAP_FAILED ? shmat((int)(o.prot >> 8), nullptr, SHM_RDONLY) : p;
  } else if (o.fd >= 0) {
    const off_t off = (off_t)((o.prot >> 8) * PageSize);

    if (o.kind == MAP_SHARED_PAGES)
      p = mmap(nullptr, o.size, PROT_READ | PROT_WRITE, MAP_SHARED, o.fd, off);

    // a file that is not open for writing: see mapBacked
    if (p == MAP_FAILED && !o.mem)
      p = mmap(nullptr, o.size, PROT_READ | PROT_WRITE, MAP_PRIVATE, o.fd, off);
  }

  if (p == MAP_FAILED) { // an access of the child is a fault
    if (o.owned && o.fd >= 0)
      close(o.fd);

    ops.push_back(
        {MappingOp::UNMAP, o.addr, o.size, 0, -1, false, nullptr, false});
    return;
  }

  r.local = (uint8_t *)p;
  regions[r.start] = r;

  if (o.kind == MAP_PRIVATE_PAGES)
    fileback[r.start] = r.end;

  ops.push_back(o);
}
} // namespace native
#endif
