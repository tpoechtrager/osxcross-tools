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
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef SYS_pidfd_send_signal
#define SYS_pidfd_send_signal 424
#endif
#ifndef SYS_pidfd_open
#define SYS_pidfd_open 434
#endif

namespace native {
// The descriptors that a fork makes, and the new helper.
struct NativeCpu::ForkEnds {
  // the channel of the new helper: the end of the loader and that of the helper
  int sv[2] = {-1, -1};
  // the lifeline: the pipe whose write end only the loader holds
  int life[2] = {-1, -1};
  int table = -1;    // the memory for the threads
  int helperFd = -1; // pidfd of the new helper
  pid_t helperPid = -1;
};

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
bool NativeCpu::holdOthers(std::vector<Channel *> &held) {
  for (bool again = true; again && !ended;) {
    again = false;

    for (auto &kv : channels) {
      Channel *ch = kv.second;

      if (ch == currentChannel ||
          std::find(held.begin(), held.end(), ch) != held.end())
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

void NativeCpu::releaseOthers(std::vector<Channel *> &held) {
  for (Channel *ch : held) {
    ch->inspected--;

    // the record of a thread that has ended may have a new owner
    if (!ch->done)
      setStop(*ch);

    ch->stateCv.notify_all();
  }

  held.clear();
}

// The channel of the new helper, the lifeline and, with real threads, the
// memory for the threads. Returns an errno.
int NativeCpu::openForkEnds(ForkEnds &p) {
  LoaderFdLimit raised;
  int error = 0;

  if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, p.sv) != 0) {
    p.sv[0] = p.sv[1] = -1;
    error = EAGAIN;
  } else if (pipe2(p.life, O_CLOEXEC) != 0) {
    p.life[0] = p.life[1] = -1;
    error = EAGAIN;
  } else if (real &&
             ((p.table = memfd_create("macho-run-threads", MFD_CLOEXEC)) < 0 ||
              ftruncate(p.table, (off_t)SHARED_COUNT * SHARED_SIZE) != 0)) {
    error = EAGAIN;
  }

  for (int *fd : {&p.sv[0], &p.sv[1], &p.life[0], &p.life[1], &p.table})
    *fd = loaderFd(*fd);

  return error;
}

// The helper of CH forks itself and takes the descriptors for the new one.
// Returns an errno.
int NativeCpu::forkHelper(Channel &ch, ForkEnds &p) {
  std::vector<uint64_t> regs = ch.regs;
  uint64_t kind = 0;
  int error = 0;

  ops.push_back({FORK_LIFE, 0, 0, 0, p.life[0], true, nullptr, false});
  ops.push_back({FORK, 0, 0, 0, p.sv[1], true, nullptr, false});
  p.life[0] = p.sv[1] = -1;
  sendBlock(ch, false);

  if (recvBlock(ch, limitOf(ch), kind) != RECEIVED || kind != TRAP_FORKED) {
    error = EAGAIN; // the next receive reports why
  } else {
    p.helperPid = (pid_t)(int64_t)ch.fault[0];
    error = p.helperPid < 0 ? EAGAIN : 0;
  }

  ch.regs = regs;
  return error;
}

// The child of copyProcess takes over: its memory, the channel to its helper
// and its lifeline.
void NativeCpu::enterChild(Channel &ch, const ForkEnds &p, Vfork *share,
                           ForkMemory &memory,
                           const std::vector<uint64_t> &ranges) {
  // The loader still names the helper of the parent. The child gives it up
  // before anything can fail: the error path kills the helper that it names.
  closeLife();
  setHelper(-1);
  becomeChild(ch, p.table);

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
  ch.sock = p.sv[0];
  lifelineFd = p.life[1];
  {
    std::lock_guard<std::mutex> l(kickLock);
    pidFd = p.helperFd;
    pid = p.helperPid;
    terminal::setHelper(p.helperPid);
  }
  sendBlock(ch, false);
#ifdef __linux__
  if (affinity)
    affinity->forkChild(pid);
#endif
}

// SHARE: vfork. The child then uses the memory as it is, and the other threads
// need not stop.
pid_t NativeCpu::copyProcess(const std::function<pid_t()> &hostFork,
                             Vfork *share) {
  Channel &ch = channel();
  std::vector<Channel *> held;
  ForkMemory memory;
  std::vector<uint64_t> ranges;
  ForkEnds ends;
  int error = 0;
  pid_t result = -1;

  if (real)
    sendBlock(ch, false); // start the threads that this one has created

  if (real && !share && !holdOthers(held))
    error = EAGAIN;

  if (!error && !share && isVforkChild() && !parentRanges(ranges))
    error = EAGAIN;

  if (!error && !share)
    error = copyMemory(memory);

  if (!error)
    error = openForkEnds(ends);

  // the helper first: if this process cannot fork then, the end of the lifeline
  // ends the new helper
  if (!error)
    error = forkHelper(ch, ends);

  if (!error) {
    LoaderFdLimit raised;
    ends.helperFd = loaderFd((int)syscall(SYS_pidfd_open, ends.helperPid, 0));
    error = ends.helperFd < 0 && errno != ENOSYS ? EAGAIN : 0;
  }

  if (!error) {
    result = hostFork();

    if (result == 0) {
      enterChild(ch, ends, share, memory, ranges);
      return 0;
    }

    error = result < 0 ? errno : 0;
#ifdef __linux__
    if (affinity)
      affinity->forkParent();
#endif
  }

  for (int fd :
       {ends.sv[0], ends.sv[1], ends.life[0], ends.life[1], ends.table})
    if (fd >= 0)
      close(fd);

  if (share && result > 0) {
    serveVfork(ch, *share);

    if (!ended) {
      hostWait(true);
      // when its loader was killed, the new helper runs the program a moment
      // longer
      waitProcess(ends.helperFd);
      hostWait(false);
    }
  }

  if (ends.helperFd >= 0)
    close(ends.helperFd);

  releaseOthers(held);
  errno = error;
  return result;
}

// The rest of the state in the child: only the thread of CH exists, in this
// process and in the helper.
void NativeCpu::becomeChild(Channel &ch, int table) {
  lostUserUs = lostSystemUs = 0;

  for (Vfork *v : vforks) // of other threads of the parent
    close(v->sock);

  vforks.clear();

  // The other threads' channels are never deleted: they waited on their
  // condition variables, and destroying one with a waiter blocks.
  for (auto &w : threadChannels) {
    if (w.get() != &ch) {
      if (w->sock >= 0)
        close(w->sock);

      w.release();
    }
  }

  threadChannels.erase(
      std::remove(threadChannels.begin(), threadChannels.end(), nullptr),
      threadChannels.end());

  if (&ch != &mainChannel && mainChannel.sock >= 0) {
    close(mainChannel.sock);
    mainChannel.sock = -1;
  }

  if (real) {
    channels.clear();
    channels[ch.id] = &ch;
    freeRecords.clear();
    usedRecords = ch.record + 1;

    for (int i = 0; i < ch.record; i++)
      freeRecords.push_back(i);

    lastOpNumber = 0;
    liveThreads = 1;
    // The thread keeps its record: the program has the address of it in memory
    // that a child of vfork shares with the parent.
    {
      std::lock_guard<std::mutex> l(kickLock);
      records.clear();
      records[ch.id] = ch.record;
    }

    ch.suspended = ch.inspected = 0;
    ch.newState.clear();
    new (&ch.stateCv) std::condition_variable;
    new (&threadEndCv) std::condition_variable;
    new (&helperGoneCv) std::condition_variable;
    threadsInHostCalls = 0;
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
    ops.push_back({REAL_THREADS,
                   (uint64_t)programWordSize | (uint64_t)ch.record << 8,
                   libStart, libSize, table, true, nullptr, false});
  }

  // its own ones, after the fork the memory is that of the parent
  startCounters();
}

// Only for a helper of a fork, which is not a child of this process: whether it
// still runs.
bool NativeCpu::helperRuns() const {
  return pidFd < 0 || waitReadable(pidFd, 0) == 0;
}

void NativeCpu::closeLife() {
  std::lock_guard<std::mutex> l(kickLock);

  for (int *fd : {&lifelineFd, &pidFd}) {
    if (*fd >= 0) {
      close(*fd);
      *fd = -1;
    }
  }
}

void NativeCpu::signalHelper(int sig) {
  std::lock_guard<std::mutex> l(kickLock);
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
