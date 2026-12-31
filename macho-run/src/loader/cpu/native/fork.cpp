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

// fork of a native program. The program runs in the helper, so two processes
// have to be copied: the helper forks itself in the system call of the program
// (operation FORK), and then this process forks. The memory of the program is a
// shared mapping of both, which a fork would not copy: the pages that exist go
// to new memfds first, and the child maps those over the old ones. The new
// helper is not a child of the new loader. A pipe that only the loader holds
// open (the lifeline) ends it with the loader, and the loader addresses it
// through a pidfd.
// vfork makes the two processes in the same way, but the child keeps the
// mappings of the parent (vfork.cpp).
#ifdef __linux__
#include "native.h"
#include "support/own-descriptors.h"
#include "support/terminal-settings.h"
#include <algorithm>
#include <fcntl.h>
#include <new>
#include <poll.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/select.h>
#include <sys/sendfile.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <system_error>
#include <thread>
#include <unistd.h>

#ifndef SYS_pidfd_send_signal
#define SYS_pidfd_send_signal 424
#endif
#ifndef SYS_pidfd_open
#define SYS_pidfd_open 434
#endif

namespace native {
// A memfd that takes a part of the memory for the child, and the ranges to
// copy: source, its offset, offset here, size.
struct NativeCpu::ForkMemory {
  struct Range {
    int fd;
    uint64_t from, to, size;
  };

  // [START, END) of the program is at OFF of TARGET.
  struct Part {
    uint64_t start, end, off;
    size_t target;
  };

  struct Target {
    std::shared_ptr<Backing> mem;
    std::vector<Range> ranges;
    uint64_t used = 0;
    int error = 0;
  };

  std::vector<Part> parts;
  std::vector<Target> targets;
};

// The data that exists in SIZE bytes of FD from OFF on, as calls of FN(offset,
// size).
template <class F>
static void forData(int fd, uint64_t off, uint64_t size, F fn) {
  for (uint64_t at = off, end = off + size; at < end;) {
    off_t s = lseek(fd, (off_t)at, SEEK_DATA);

    if (s < 0 || (uint64_t)s >= end)
      return; // ENXIO: only a hole is left

    off_t e = lseek(fd, s, SEEK_HOLE);

    at = e < 0 ? end : std::min(end, (uint64_t)e);
    fn((uint64_t)s, at - (uint64_t)s);
  }
}

static int copyRange(int to, const uint64_t at, int from, uint64_t off,
                     uint64_t size) {
  if (lseek(to, (off_t)at, SEEK_SET) < 0)
    return errno;

  off_t in = (off_t)off;

  while (size) {
    ssize_t n =
        sendfile(to, from, &in, (size_t)std::min<uint64_t>(size, 1u << 30));

    if (n < 0 && errno == EINTR)
      continue;

    if (n <= 0)
      return n < 0 ? errno : EIO;

    size -= (uint64_t)n;
  }

  return 0;
}

// Copies the memory of the program that the child gets a copy of: not the pages
// of files and shared mappings. Large memory goes to several memfds, one thread
// each: writes to one memfd exclude each other in the kernel. Returns an errno.
int NativeCpu::copyMemory(ForkMemory &f) {
  const uint64_t perThread = 8ull << 20;
  uint64_t total = 0;

  for (auto &kv : regions) {
    const Region &r = kv.second;

    if (r.mem && !r.shared) {
      forData(r.mem->fd, r.off, r.end - r.start,
              [&](uint64_t, uint64_t n) { total += n; });
    }
  }

  const uint64_t cpus =
      real ? std::max(1u, std::thread::hardware_concurrency()) : 1;
  const uint64_t n =
      std::max<uint64_t>(1, std::min({cpus, total / perThread, (uint64_t)4}));
  const uint64_t share = total / n + 1; // bytes of data per target
  uint64_t filled = 0;                  // of the last target
  const Region *before = nullptr;
  f.targets.resize(1);

  // Neighbours in one memfd stay neighbours, so that the kernel lists them as
  // before (region()). Others get a gap.
  auto place = [&](uint64_t start, uint64_t size, bool adjacent) {
    ForkMemory::Target &t = f.targets.back();

    if (!adjacent) {
      t.used += t.used ? PageSize : 0;
      t.used += hugeGap(start, size, t.used);
    }

    f.parts.push_back({start, start + size, t.used, f.targets.size() - 1});
    t.used += size;
  };

  for (auto &kv : regions) {
    const Region &r = kv.second;

    if (!r.mem || r.shared) {
      before = nullptr;
      continue;
    }

    uint64_t done = 0; // of the region: has a place
    bool adjacent = before && before->end == r.start && before->mem == r.mem &&
                    before->off + (before->end - before->start) == r.off;

    forData(r.mem->fd, r.off, r.end - r.start,
            [&](uint64_t off, uint64_t size) {
              uint64_t at = off - r.off;

              while (size) {
                if (filled >=
                    share) { // the rest of the region goes to the next target
                  if (at > done) {
                    place(r.start + done, at - done, adjacent);
                    done = at;
                  }

                  f.targets.emplace_back();
                  adjacent = false;
                  filled = 0;
                }

                uint64_t k = std::min(size, share - filled);
                k = std::min(size, (k + PageSize - 1) & ~(PageSize - 1));
                // Its offset in the target follows when the part has its place:
                // the address of the program until then.
                f.targets.back().ranges.push_back(
                    {r.mem->fd, r.off + at, r.start + at, k});
                filled += k;
                at += k;
                size -= k;
              }
            });

    place(r.start + done, r.end - r.start - done, adjacent);
    before = &r;
  }

  for (size_t i = 0; i < f.targets.size(); i++) {
    ForkMemory::Target &t = f.targets[i];
    t.mem = newBacking(std::max(t.used, (uint64_t)PageSize),
                       i + 1 == f.targets.size() ? ArenaSize : 0);

    if (!t.mem)
      return errno == EMFILE || errno == ENFILE ? EAGAIN : ENOMEM;

    t.mem->used = t.used + PageSize;
    auto part = f.parts.begin();

    for (auto &r : t.ranges) { // both are in the order of the addresses
      while (part->end <= r.to)
        ++part;

      r.to = part->off + (r.to - part->start);
    }
  }

  FileSizeLimit raised;
  auto copy = [](ForkMemory::Target *t) {
    for (auto &r : t->ranges)
      if (!t->error)
        t->error = copyRange(t->mem->fd, r.to, r.fd, r.from, r.size);
  };
  std::vector<std::thread> threads;

  for (size_t i = 1; i < f.targets.size(); i++) {
    try {
      threads.emplace_back(copy, &f.targets[i]);
    } catch (std::system_error &) {
      copy(&f.targets[i]);
    }
  }

  copy(&f.targets[0]);

  for (auto &t : threads)
    t.join();

  for (auto &t : f.targets)
    if (t.error)
      return ENOMEM;

  return 0;
}

int waitReadable(int fd, int ms) {
  pollfd p = {fd, POLLIN, 0};
  int r = poll(&p, 1, ms);

  if (r >= 0 || errno != EINVAL)
    return r;

  // The program has set its descriptor limit to 0, and poll takes no more
  // descriptors than that. select looks only at the size of the descriptor
  // table. An fd_set is too small for the descriptors of the loader.
  const size_t bits = 8 * sizeof(unsigned long);
  std::vector<unsigned long> set((size_t)fd / bits + 1);
  timeval limit = {ms / 1000, ms % 1000 * 1000};
  set[(size_t)fd / bits] = 1ul << (size_t)fd % bits;
  return select(fd + 1, (fd_set *)set.data(), nullptr, nullptr,
                ms < 0 ? nullptr : &limit);
}

bool waitProcess(int pidfd) {
  int r;

  while ((r = waitReadable(pidfd, -1)) < 0 && errno == EINTR) {
  }

  return r > 0;
}

// Real threads: stops the other threads of the program, also those that start
// meanwhile. They are in the loader or wait in the helper then, and none
// changes the memory. They stay so until releaseOthers. False: the program
// ends.
bool NativeCpu::holdOthers(std::vector<Chan *> &held) {
  for (bool again = true; again && !ended;) {
    again = false;

    for (auto &kv : chans) {
      Chan *ch = kv.second;

      if (ch == tc || std::find(held.begin(), held.end(), ch) != held.end())
        continue;

      held.push_back(ch);
      ch->inspected++;
      setStop(*ch);
      // releases the lock: the list of the threads may have changed
      waitStopped(*ch);
      again = true;
      break;
    }
  }

  return !ended;
}

void NativeCpu::releaseOthers(std::vector<Chan *> &held) {
  for (Chan *ch : held) {
    ch->inspected--;

    // the record of a thread that has ended may have a new owner
    if (!ch->done)
      setStop(*ch);

    ch->cv.notify_all();
  }

  held.clear();
}

// SHARE: vfork. The child then uses the memory as it is, and the other threads
// need not stop.
pid_t NativeCpu::copyProcess(const std::function<pid_t()> &hostFork,
                             Vfork *share) {
  Chan &ch = channel();
  std::vector<Chan *> held;
  ForkMemory memory;
  std::vector<uint64_t> ranges;
  int sv[2] = {-1, -1}, life[2] = {-1, -1}, table = -1, helperFd = -1,
      error = 0;
  pid_t helperPid = -1, result = -1;

  if (real)
    sendBlock(ch, false); // start the threads that this one has created

  if (real && !share && !holdOthers(held))
    error = EAGAIN;

  if (!error && !share && isVforkChild() && !parentRanges(ranges))
    error = EAGAIN;

  if (!error && !share)
    error = copyMemory(memory);

  if (!error) {
    LoaderFdLimit raised;

    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv) != 0) {
      sv[0] = sv[1] = -1;
      error = EAGAIN;
    } else if (pipe2(life, O_CLOEXEC) != 0) {
      life[0] = life[1] = -1;
      error = EAGAIN;
    } else if (real &&
               ((table = memfd_create("macho-run-threads", MFD_CLOEXEC)) < 0 ||
                ftruncate(table, (off_t)SHARED_COUNT * SHARED_SIZE) != 0)) {
      error = EAGAIN;
    }

    for (int *fd : {&sv[0], &sv[1], &life[0], &life[1], &table})
      *fd = loaderFd(*fd);
  }

  // the helper first: if this process cannot fork then, the end of the lifeline
  // ends the new helper
  if (!error) {
    std::vector<uint64_t> regs = ch.regs;
    uint64_t kind = 0;

    ops.push_back({FORK_LIFE, 0, 0, 0, life[0], true, nullptr, false});
    ops.push_back({FORK, 0, 0, 0, sv[1], true, nullptr, false});
    life[0] = sv[1] = -1;
    sendBlock(ch, false);

    if (recvBlock(ch, limitOf(ch), kind) != RECEIVED || kind != TRAP_FORKED) {
      error = EAGAIN; // the next receive reports why
    } else {
      helperPid = (pid_t)(int64_t)ch.fault[0];
      error = helperPid < 0 ? EAGAIN : 0;
    }

    ch.regs = regs;
  }

  if (!error) {
    LoaderFdLimit raised;
    helperFd = loaderFd((int)syscall(SYS_pidfd_open, helperPid, 0));
    error = helperFd < 0 && errno != ENOSYS ? EAGAIN : 0;
  }

  if (!error) {
    result = hostFork();

    if (result == 0) {
      becomeChild(ch, table);

      if (share) {
        joinParent(*share);
      } else {
        takeCopies(memory);

        if (isVforkChild()) {
          leaveParent();
          handler->loadRanges(ranges);
        }
      }

      close(ch.sock);
      ch.sock = sv[0];
      closeLife();
      lifeFd = life[1];
      {
        std::lock_guard<std::mutex> l(tidMu);
        pidFd = helperFd;
        pid = helperPid;
        terminal::setHelper(helperPid);
      }
      sendBlock(ch, false);
#ifdef __linux__
      if (affinity)
        affinity->forkChild(pid);
#endif
      return 0;
    }

    error = result < 0 ? errno : 0;
#ifdef __linux__
    if (affinity)
      affinity->forkParent();
#endif
  }

  for (int fd : {sv[0], sv[1], life[0], life[1], table})
    if (fd >= 0)
      close(fd);

  if (share && result > 0) {
    serveVfork(ch, *share);

    if (!ended) {
      hostWait(true);
      // when its loader was killed, the new helper runs the program a moment
      // longer
      waitProcess(helperFd);
      hostWait(false);
    }
  }

  if (helperFd >= 0)
    close(helperFd);

  releaseOthers(held);
  errno = error;
  return result;
}

// The rest of the state in the child: only the thread of CH exists, in this
// process and in the helper.
void NativeCpu::becomeChild(Chan &ch, int table) {
  lostUserUs = lostSystemUs = 0;

  for (Vfork *v : vforks) // of other threads of the parent
    close(v->sock);

  vforks.clear();

  // The other threads' channels are never deleted: they waited on their
  // condition variables, and destroying one with a waiter blocks.
  for (auto &w : workers) {
    if (w.get() != &ch) {
      if (w->sock >= 0)
        close(w->sock);

      w.release();
    }
  }

  workers.erase(std::remove(workers.begin(), workers.end(), nullptr),
                workers.end());

  if (&ch != &mainChan && mainChan.sock >= 0) {
    close(mainChan.sock);
    mainChan.sock = -1;
  }

  if (real) {
    chans.clear();
    chans[ch.id] = &ch;
    records.clear();
    freeRecords.clear();
    usedRecords = ch.record + 1;

    for (int i = 0; i < ch.record; i++)
      freeRecords.push_back(i);

    opSeq = 0;
    live = 1;
    // The thread keeps its record: the program has the address of it in memory
    // that a child of vfork shares with the parent.
    records[ch.id] = ch.record;
    ch.suspended = ch.inspected = 0;
    ch.newState.clear();
    new (&ch.cv) std::condition_variable;
    new (&endCv) std::condition_variable;
    new (&goneCv) std::condition_variable;
    hostWaits = 0;
    watched = helperGone = false;

    if (watchFd >= 0) {
      close(watchFd);
      watchFd = -1;
    }

    primary = &ch;

    if (mmap(shared, (size_t)SHARED_COUNT * SHARED_SIZE, PROT_READ | PROT_WRITE,
             MAP_SHARED | MAP_FIXED, table, 0) == MAP_FAILED) {
      throw Fail(EXIT_INTERNAL,
                 "cannot map the memory for the threads after a fork");
    }

    *lastSignal() = 1;
    setProgramPid();
    ops.push_back({REAL_THREADS, (uint64_t)guestWord | (uint64_t)ch.record << 8,
                   libStart, libSize, table, true, nullptr, false});
  }

  // its own ones, after the fork the memory is that of the parent
  startCounters();
}

// The child maps the copies of the memory over the mappings of the parent.
void NativeCpu::takeCopies(ForkMemory &f) {
  for (auto &p : f.parts) {
    split(p.start);
    split(p.end);

    for (auto it = regions.find(p.start);
         it != regions.end() && it->first < p.end; ++it) {
      Region &r = it->second;
      r.mem = f.targets[p.target].mem;
      r.off = p.off + (r.start - p.start);

      if (r.lazy) // still the file, in both new processes
        continue;

      if (!mapLocal(r)) {
        throw Fail(EXIT_INTERNAL,
                   "cannot map the memory of the program after a fork");
      }

      pushMap(r);
    }
  }

  arenas.assign(1, f.targets.back().mem);
  nextArena = 0;
}

// Only for a helper of a fork, which is not a child of this process: whether it
// still runs.
bool NativeCpu::helperRuns() const {
  return pidFd < 0 || waitReadable(pidFd, 0) == 0;
}

void NativeCpu::closeLife() {
  std::lock_guard<std::mutex> l(tidMu);

  for (int *fd : {&lifeFd, &pidFd}) {
    if (*fd >= 0) {
      close(*fd);
      *fd = -1;
    }
  }
}

void NativeCpu::signalHelper(int sig) {
  std::lock_guard<std::mutex> l(tidMu);
  signalHelperLocked(sig);
}

void NativeCpu::signalHelperLocked(int sig) {
  if (pid <= 0)
    return;

  if (pidFd >= 0)
    syscall(SYS_pidfd_send_signal, pidFd, sig, nullptr, 0);
  else
    kill(pid, sig);
}

// See killHelper: this helper has another parent. Its status is not known.
void NativeCpu::killForkedHelper(bool wait) {
  signalHelper(SIGKILL);

  if (wait && pidFd >= 0)
    waitProcess(pidFd);
}
} // namespace native
#endif
