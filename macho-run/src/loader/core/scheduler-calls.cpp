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

#include "core/machine.h"
#include "core/scheduler.h"
#include "guest/darwin-errors.h"
#include "signals/signals.h"
#include <algorithm>

void Scheduler::block(uint64_t key, uint32_t value, uint64_t us) {
  Thread *th = cur;
  uint64_t all = m.arch().ws == 4 ? 0xffffffffull : ~0ull;
  us &= all;
  th->state = BLOCKED;
  th->key = key;
  th->value = value;
  th->shared = m.mem().isShared(key);
  th->hasDeadline = us != all; // all ones: no timeout

  if (th->hasDeadline)
    th->deadline = now() + us / 1e6;

  th->seq = ++bseq;
  th->hasRet = true;
  th->ret = 0;
  th->sigWait = false;
  switchAsked = true;
  m.cpu().stop();
}

uint64_t Scheduler::wake(uint64_t key, int64_t n) {
  std::vector<Thread *> w;

  for (auto &t : order)
    if (t->state == BLOCKED && t->key == key)
      w.push_back(t.get());

  std::sort(w.begin(), w.end(),
            [](Thread *a, Thread *b) { return a->seq < b->seq; });
  if (n >= 0 && (uint64_t)n < w.size())
    w.resize(n);

  for (Thread *t : w) {
    t->state = READY;
    t->hasRet = true;
    t->ret = 0;
  }

  return w.size();
}

void Scheduler::syscall(uint64_t num, uint64_t r0, uint64_t r1) {
  Memory &mem = m.mem();
  const ArchInfo &ai = m.arch();

  // an address or a thread number: arm64_32 leaves the upper half of the
  // register undefined
  if (ai.ws == 4)
    r0 = (uint32_t)r0;

  switch (num) {
  // mrun_tnew(block): block = entry, fn, arg, stack base, stack size, number of
  // the thread
  case guest::Call::THREAD_CREATE: {
    uint64_t b[6];

    for (int i = 0; i < 6; i++)
      b[i] = mem.readWord(r0 + i * ai.ws, ai.ws);

    if (m.cpu().realThreads()) { // the thread runs on a thread of the host
      uint64_t top = (b[3] + b[4]) & ~15ull;
      uint64_t sp = top;

      if (ai.kind == ARCH_I386) { // the cdecl frame of startThread
        uint32_t frame[4] = {0, (uint32_t)b[1], (uint32_t)b[2], 0};
        m.mem().mustWrite(top - 20, frame, sizeof frame);
        sp = top - 20;
      } else if (ai.x86) {
        // as after a call: the (zero) return address is at [rsp]
        m.mem().writeWord(top - 8, 0, 8);
        sp = top - 8;
      }

      int error = m.cpu().spawnThread(b[0], sp, b[1], b[2], b[5]);

      if (error)
        m.signals().threadGone(b[5]);

      m.setRet(error);
      break;
    }

    Thread *t = new Thread(b[5]);
    t->entry = b[0];
    t->fn = b[1];
    t->arg = b[2];
    t->stack = b[3];
    t->size = b[4];
    order.emplace_back(t);
    rearm = true;
    m.cpu().stop();
    m.setRet(0);
    break;
  }

  // mrun_fwait(address, value, microseconds or -1): 0 woken, 1 timeout, 2 the
  // word was not equal to the value
  case guest::Call::THREAD_WAIT: {
    if ((uint32_t)mem.readWord(r0, 4) != (uint32_t)r1) {
      m.setRet(2);
      break;
    }

    block(r0, (uint32_t)r1, m.reg(Reg::ARG2));
    break;
  }

  // mrun_fwait_sig(address, value, microseconds or -1): as mrun_fwait; 3: a
  // signal of the guest ended the wait (or came before it)
  case guest::Call::THREAD_WAIT_SIGNAL: {
    // the helper waited, and a host signal ended the wait: 4 waits again
    if (m.cpu().realThreads()) {
      m.setRet(m.signals().interruptCall(false) ? 3 : 4);
      break;
    }

    if ((uint32_t)mem.readWord(r0, 4) != (uint32_t)r1) {
      m.setRet(2);
      break;
    }

    if (m.signals().takesSignal(currentId())) {
      m.setRet(3);
      break;
    }

    block(r0, (uint32_t)r1, m.reg(Reg::ARG2));
    cur->sigWait = true;
    break;
  }

  // mrun_fwake(address, n or -1): the number woken
  case guest::Call::THREAD_WAKE: {
    int64_t n = ai.ws == 4 ? (int64_t)(int32_t)r1 : (int64_t)r1;
    m.setRet(wake(r0, n));
    break;
  }

  case guest::Call::THREAD_YIELD:
    if (m.cpu().realThreads())
      break; // the helper yields itself; not reached

    switchAsked = true;
    m.cpu().stop();
    break; // mrun_tyield

  // mrun_texit(tid): the thread ends; the word TID becomes 0 and its waiters
  // wake (like CLONE_CHILD_CLEARTID)
  case guest::Call::THREAD_EXIT:
    cur->state = DONE;
    switchAsked = true;
    m.cpu().stop();

    if (r0) {
      mem.writeWord(r0, 0, 4);
      wake(r0, -1);
    }

    break;

  default:
    throw Fail(EXIT_BAD_SYSCALL,
               fmt("unknown system call %llu at %s", (unsigned long long)num,
                   m.where().c_str()));
  }
}
