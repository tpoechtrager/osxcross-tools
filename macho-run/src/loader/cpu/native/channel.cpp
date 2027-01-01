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

// The messages between the loader and the helper, and the direct system calls.

#ifdef __linux__
#include "native.h"
#include "support/own-descriptors.h"
#include <cstring>
#include <errno.h>
#include <sched.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <unistd.h>

namespace native {
static void cpuRelax() {
#if defined(__x86_64__)
  __builtin_ia32_pause();
#endif
}

// How many descriptors one message of CHUNK operations may carry.
static size_t descriptorsPerMessage(size_t chunk) {
  // The helper has the hard limit of the loader and cannot go on without a
  // descriptor of the message.
  rlimit limit;
  return getrlimit(RLIMIT_NOFILE, &limit) == 0 && limit.rlim_max < 4 * chunk
             ? 8
             : chunk;
}

// Sends MSG with FDS. False: the helper has ended.
static bool sendWithFds(int sock, std::vector<uint8_t> &msg,
                        const std::vector<int> &fds) {
  iovec iov = {msg.data(), msg.size()};
  msghdr mh;
  memset(&mh, 0, sizeof mh);
  mh.msg_iov = &iov;
  mh.msg_iovlen = 1;
  std::vector<char> ctl;

  if (!fds.empty()) {
    ctl.assign(CMSG_SPACE(fds.size() * sizeof(int)), 0);
    mh.msg_control = ctl.data();
    mh.msg_controllen = ctl.size();
    cmsghdr *c = CMSG_FIRSTHDR(&mh);
    c->cmsg_level = SOL_SOCKET;
    c->cmsg_type = SCM_RIGHTS;
    c->cmsg_len = CMSG_LEN(fds.size() * sizeof(int));
    memcpy(CMSG_DATA(c), fds.data(), fds.size() * sizeof(int));
  }

  ssize_t r = sendmsg(sock, &mh, MSG_NOSIGNAL);

  if (r < 0 && errno == ETOOMANYREFS) {
    // The descriptors in flight of all processes of the user count against
    // the descriptor limit of the sender. The program may have lowered its
    // limit, and others receive theirs soon.
    LoaderFdLimit raised;
    const double until = nowS() + 10;

    while ((r = sendmsg(sock, &mh, MSG_NOSIGNAL)) < 0 &&
           errno == ETOOMANYREFS && nowS() < until) {
      usleep(1000);
    }

    if (r < 0 && errno == ETOOMANYREFS) {
      throw Fail(EXIT_INTERNAL, "cannot pass a descriptor to the helper: too "
                                "many in flight for ulimit -n");
    }
  }

  return r >= 0;
}

void NativeCpu::sendBlock(Channel &ch, bool go) {
  if (!go && ops.empty())
    return;

  ch.running = go;

  if (ch.direct && answerDirect(ch, go && ops.empty()))
    return;

  std::vector<Op> pending;
  pending.swap(ops);

  if (!vforks.empty())
    noteChanges(pending);

  size_t i = 0;
  const size_t chunk = MAX_OPS;
  const size_t fdMax = descriptorsPerMessage(chunk);
  auto withFd = [](const Op &o) {
    return o.kind == MappingOp::MAP_SHARED_PAGES ||
           o.kind == MappingOp::MAP_PRIVATE_PAGES ||
           o.kind == MappingOp::SPAWN || o.kind == MappingOp::REAL_THREADS ||
           o.kind == MappingOp::FORK_LIFE || o.kind == MappingOp::FORK ||
           o.kind == MappingOp::INSN_COUNTS;
  };
  const size_t rb = (size_t)slots->nregs * slots->wsize;
  do {
    size_t k = 0;

    for (size_t n = 0; k < chunk && i + k < pending.size(); k++)
      if (withFd(pending[i + k]) && ++n > fdMax)
        break;

    bool last = i + k >= pending.size();
    std::vector<uint8_t> msg(24 + rb + k * 32);
    // With real threads the helper applies the operations of different messages
    // in the order of the numbers.
    uint64_t hdr[3] = {k, last && go ? 1u : 0u, real && k ? ++lastOpNumber : 0};
    memcpy(msg.data(), hdr, 24);

    storeBlock(&msg[24], ch.regs);

    std::vector<int> fds;

    for (size_t j = 0; j < k; j++) {
      const Op &o = pending[i + j];
      uint64_t w[4] = {o.kind, o.addr, o.size, o.prot};
      memcpy(&msg[24 + rb + j * 32], w, 32);

      if (withFd(o))
        fds.push_back(o.fd);
    }

    const bool sent = sendWithFds(ch.sock, msg, fds);

    for (size_t j = 0; j < k; j++)
      if (pending[i + j].owned)
        close(pending[i + j].fd);

    if (!sent) { // the helper died: the next receive reports how
      for (size_t j = k; i + j < pending.size(); j++)
        if (pending[i + j].owned)
          close(pending[i + j].fd);

      return;
    }

    i += k;
  } while (i < pending.size());
}

// Polls of a channel before the loader sleeps in poll(). On an x86_64 PC a
// wake-up costs about 57 us and the polls save it. On the aarch64 phone
// (Dimensity 9000) they only cost: compiling hello.cpp took 1.33 s without and
// 1.53 s with 200 polls, so only x86_64 polls. None with one CPU either, where
// the helper cannot run during them.
static int spinTries() {
  static const int Tries = [] {
#if defined(__x86_64__)
    cpu_set_t set;

    return sched_getaffinity(0, sizeof set, &set) == 0 && CPU_COUNT(&set) > 1
               ? 200
               : 0;
#else
    return 0;
#endif
  }();
  return Tries;
}

// Most calls hold the lock for a few microseconds, and to sleep and wake up
// takes several times that. So the thread first tries again for a while, where
// the loader polls at all.
void NativeCpu::takeLock(std::unique_lock<std::mutex> &l) {
  for (int i = 0; i < spinTries(); i++) {
    if (l.try_lock())
      return;

    for (int j = 0; j < 8; j++)
      cpuRelax();
  }

  l.lock();
}

// Continues the program after a trap and gives up the lock. An answer without
// operations needs no order among the threads, so it is sent without the lock:
// the system call that wakes the program takes most of the time.
void NativeCpu::answer(Channel &ch, std::unique_lock<std::mutex> &l) {
  if (!ops.empty()) {
    sendBlock(ch);
    l.unlock();
    return;
  }

  ch.running = true;
  l.unlock();

  if (!ch.direct || !answerDirect(ch, true))
    sendRegs(ch);
}

void NativeCpu::sendRegs(Channel &ch) {
  const uint64_t hdr[3] = {0, 1, 0};
  std::vector<uint8_t> msg(sizeof hdr + (size_t)slots->nregs * slots->wsize);
  memcpy(msg.data(), hdr, sizeof hdr);
  storeBlock(&msg[sizeof hdr], ch.regs);
  // an error: the next receive reports how the helper ended
  send(ch.sock, msg.data(), msg.size(), MSG_NOSIGNAL);
}

// The program can change its record at any time: only this copy of the
// registers counts.
void NativeCpu::takeDirect(Channel &ch) {
  const DirectAsk *a = directAsk(ch);
  static_assert(
      offsetof(DirectAsk, regs) == DIRECT_ASK - DIRECT_LISTENING &&
          offsetof(DirectAnswer, result) == DIRECT_RESULT - DIRECT_ANSWER &&
          offsetof(DirectAnswer, answered) == DIRECT_ANSWERED - DIRECT_ANSWER &&
          offsetof(DirectAnswer, moved) == DIRECT_MOVED - DIRECT_ANSWER,
      "native-runner/direct-call.h");
  loadBlock(ch.regs, reinterpret_cast<const uint8_t *>(a->regs));
  ch.asked = ch.regs;
  ch.direct = true;
}

bool NativeCpu::answerDirect(Channel &ch, bool last) {
  DirectAnswer *a = directAnswer(ch);
  ch.direct = false;

  if (last) {
    const uint64_t result = ch.regs[slots->ret];
    ch.asked[slots->ret] = result;

    if (ch.regs == ch.asked) {
      uint32_t wait = DIRECT_WAIT;
      a->result = result;
      a->answered++;

      if (__atomic_compare_exchange_n(&a->answer, &wait, DIRECT_DONE, false,
                                      __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        return true;
      }

      a->answered--; // the program waits at the socket by now
    }
  }

  a->moved++;
  __atomic_store_n(&a->answer, DIRECT_SOCKET, __ATOMIC_RELEASE);
  return false;
}

NativeCpu::RecvResult NativeCpu::recvBlock(Channel &ch, double deadline,
                                           uint64_t &kind, bool direct) {
  const size_t rb = (size_t)slots->nregs * slots->wsize;
  uint32_t *listening =
      direct && x86 && spinTries() ? &directAsk(ch)->listening : nullptr;
  std::vector<uint8_t> buf(rb + 48);

  for (;;) {
    int ms = -1;

    if (deadline) {
      double left = deadline - nowS();

      if (left <= 0)
        return TIMED_OUT;

      ms = (int)(left * 1000) + 1;
    }

    // The program usually sends its next system call within a few microseconds.
    // Waking a sleeping process takes several times that.
    ssize_t n = -1;
    bool again = true, called = false;

    if (listening)
      __atomic_store_n(listening, 1, __ATOMIC_RELEASE);

    for (int i = 0; i < spinTries() && again; i++) {
      if (listening) {
        for (int j = 0; j < 8 && !called; j++) {
          called = !__atomic_load_n(listening, __ATOMIC_ACQUIRE);
          cpuRelax();
        }

        if (called)
          break;
      }

      n = ::recv(ch.sock, buf.data(), buf.size(), MSG_DONTWAIT);
      // 0 is the end of the channel, unless the helper has sent its last
      // message and closed the socket while this call looked at the queue (the
      // kernel reports the close but not the message). poll() and a recv
      // without MSG_DONTWAIT below see both.
      again = (n < 0 && errno == EAGAIN) || n == 0;
    }

    // The program and this thread both clear the word: whoever does it first
    // decides how the call comes. If the program was first, it waits for an
    // answer to this call, whatever the last recv has said.
    if (listening && !called &&
        !__atomic_exchange_n(listening, 0, __ATOMIC_ACQ_REL)) {
      called = n <= 0;
    }

    if (called) {
      takeDirect(ch);
      kind = TRAP_SYSCALL;
      memset(ch.fault, 0, sizeof ch.fault);
      return RECEIVED;
    }

    if (again) {
      int pr = waitReadable(ch.sock, ms);

      if (pr < 0 && errno == EINTR)
        continue;

      if (pr == 0)
        continue; // re-check the deadline

      n = pr < 0 ? -1 : ::recv(ch.sock, buf.data(), buf.size(), 0);
    }

    if (n < 0 && errno == EINTR)
      continue;

    if (n != (ssize_t)rb + 48)
      return HELPER_ENDED;

    memcpy(&kind, &buf[rb], 8);
    memcpy(ch.fault, &buf[rb + 8], 32);

    loadBlock(ch.regs, buf.data());
    return RECEIVED;
  }
}

void NativeCpu::loadBlock(std::vector<uint64_t> &regs, const uint8_t *p) const {
  for (int s = 0; s < slots->nregs; s++) {
    if (slots->wsize == 8) {
      memcpy(&regs[s], p + s * 8, 8);
    } else {
      uint32_t v;
      memcpy(&v, p + s * 4, 4);
      regs[s] = v;
    }
  }
}

void NativeCpu::storeBlock(uint8_t *p,
                           const std::vector<uint64_t> &regs) const {
  for (int s = 0; s < slots->nregs; s++) {
    if (slots->wsize == 8) {
      memcpy(p + s * 8, &regs[s], 8);
    } else {
      uint32_t v = (uint32_t)regs[s];
      memcpy(p + s * 4, &v, 4);
    }
  }
}
} // namespace native
#endif
