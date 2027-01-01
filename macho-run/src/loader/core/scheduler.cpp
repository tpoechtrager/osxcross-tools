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

// The thread scheduler: which thread runs, virtual time, deadlock detection
// (122), clrex between threads and the preemption rule for __mrunlibc. See
// core/scheduler.h.
#include <algorithm>
#include <chrono>
#include <thread>
#include <time.h>
#include "core/scheduler.h"
#include "core/machine.h"
#include "guest/darwin-errors.h"
#include "macho/format.h"
#include "signals/signals.h"
#include "syscalls/syscalls.h"

Scheduler::~Scheduler() {
  // The CPU (a member of Machine declared before the scheduler) is still alive
  // here.
  if (initial)
    m.cpu().contextFree(initial);

  for (auto &t : order)
    if (t->ctx)
      m.cpu().contextFree(t->ctx);
}

void Scheduler::setup(const Bytes &libImg) {
  const ArchInfo &ai = m.arch();
  mainThread = new Thread(1);
  order.emplace_back(mainThread);
  cur = mainThread;

  if (!libImg.empty()) {
    for (const SegInfo &seg : machoSegments(libImg)) {
      for (const Section &s : seg.secs) {
        if (s.name == "__mrunlibc") {
          libcLo = s.addr;
          libcHi = s.addr + s.size;
        }
      }
    }
  }

  // The native runner needs no clrex page: it interrupts the program with a
  // signal, and the return from it clears the exclusive monitor.
  if (!ai.x86 && !m.options().native) {
    static const uint8_t ClrexA64[4] = {0x5f, 0x30, 0x03, 0xd5};
    static const uint8_t ClrexArm[4] = {0x1f, 0xf0, 0x7f, 0xf5};
    m.mem().mmapOrDie(ClrexStub, 0x4000, MEM_R | MEM_X);
    m.mem().mustWrite(ClrexStub, ai.a64 ? ClrexA64 : ClrexArm, 4);
  }

  initial = m.cpu().contextSave();
}

void Scheduler::forkChild() {
  m.callWorkers().forkChild();

  for (size_t i = order.size(); i-- > 0;) {
    if (order[i].get() != cur) {
      if (order[i]->ctx)
        m.cpu().contextFree(order[i]->ctx);

      order.erase(order.begin() + i);
    }
  }

  if (cur != mainThread)
    mainThread = nullptr;

  if (cur)
    cur->suspended = 0;
}

uint64_t Scheduler::currentId() const {
  uint64_t id = m.cpu().threadId();

  return id ? id : cur ? cur->id : 1;
}

std::string Scheduler::whereSuffix() const {
  uint64_t id = m.cpu().threadId();

  if (id > 1)
    return fmt(" (thread %llu)", (unsigned long long)id);

  if (cur && (order.size() > 1 || cur != mainThread))
    return fmt(" (thread %llu)", (unsigned long long)cur->id);

  return "";
}

double Scheduler::now() const {
  timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec + ts.tv_nsec / 1e9 + virtualSkew();
}

uint64_t Scheduler::curPc() {
  return m.cpu().reg(Reg::PC); // ARM32: includes the Thumb bit
}

Scheduler::Waits Scheduler::wakeThreads(double t) {
  Waits w;
  bool interrupted = false;

  for (auto &th : order) {
    uint32_t word;
    w.host |= th->state == IN_HOST && !CallWorkers::answered(th->worker);

    if (th->state == BLOCKED && th->shared) {
      w.shared = true;

      if (m.mem().read(th->key, &word, 4) && word != th->value)
        th->state = READY; // as after mrun_fwake, HASRET and RET are set
    }

    if (th->state == BLOCKED && th->hasDeadline && th->deadline <= t) {
      th->state = READY;
      th->hasRet = true;
      th->ret = 1;
    }

    // One thread at a time: a signal of the process goes to one thread.
    if (th->state == BLOCKED && th->sigWait) {
      w.signal = true;

      if (!interrupted && m.signals().takesSignal(th->id)) {
        interrupted = true;
        th->state = READY;
        th->hasRet = true;
        th->ret = 3;
      }
    }
  }

  return w;
}

Scheduler::Thread *Scheduler::nextReady() {
  size_t n = order.size(), i = 0;

  for (; i < n; i++)
    if (order[i].get() == cur)
      break;

  for (size_t k = 1; k <= n; k++) {
    Thread *th = order[(i + k) % n].get();

    if ((th->state == READY ||
         (th->state == IN_HOST && CallWorkers::answered(th->worker))) &&
        !th->suspended) {
      return th;
    }
  }

  return nullptr;
}

Scheduler::Blocked Scheduler::blockedThreads() const {
  Blocked b;

  for (auto &th : order) {
    if (th->state != BLOCKED)
      continue;

    b.text += (b.count++ ? ", " : "") + fmt("thread %llu waits at 0x%llx",
                                            (unsigned long long)th->id,
                                            (unsigned long long)th->key);
    if (th->hasDeadline && (!b.timeout || th->deadline < b.earliest)) {
      b.timeout = true;
      b.earliest = th->deadline;
    }
  }

  return b;
}

bool Scheduler::waitOutside(double t, double timer, const Blocked &b,
                            const Waits &w) {
  // It does not jump at all while a child process runs: the program may wait
  // for it, by polling or for SIGCHLD. The same while a thread waits for a
  // word in shared memory, which another process may change. A program that
  // has a parent here or has started a process may poll for one that is not
  // its child (a lock file of a sibling), so its short waits take their time.
  // And not while a thread waits in the host.
  const double next = b.timeout && timer > 0 ? std::min(timer, b.earliest)
                      : b.timeout            ? b.earliest
                                             : timer;

  const bool polls =
      next - t <= 0.101 && m.syscalls().childProcesses().otherProcesses();

  if (w.shared || w.host
          ? next <= 0 || next > t
          : next > t &&
                (polls || m.syscalls().childProcesses().childRunning())) {
    double left = w.shared ? 0.0005 : 0.05;

    if (next > 0)
      left = std::min(left, next - t);

    if (w.signal || w.host) {
      m.signals().waitHost(left, w.signal, [&] {
        return std::any_of(order.begin(), order.end(), [](const ThreadP &th) {
          return th->state == IN_HOST && !th->suspended &&
                 CallWorkers::answered(th->worker);
        });
      });
    } else {
      std::this_thread::sleep_for(std::chrono::duration<double>(left));
    }

    return true;
  }

  return false;
}

void Scheduler::advanceClock(double t, double timer, const Blocked &b,
                             const Waits &w, bool &fired) {
  // for example the SIGCHLD of a child that has just ended
  if (w.signal && m.signals().hostSignalArrived())
    return;

  if (timer > 0 && (b.timeout ? timer < b.earliest : !fired)) {
    if (timer > t)
      skew.store(virtualSkew() + (timer - t));

    fired = !b.timeout;
    m.signals().fireTimer();
    return;
  }

  if (!b.timeout && w.signal && m.signals().hostSignalsPossible()) {
    // a signal from the host can end a wait
    m.signals().waitHost(0.05, true, [] { return false; });
    return;
  }

  if (!b.timeout) {
    throw Fail(EXIT_DEADLOCK,
               fmt("deadlock: all %zu threads are blocked (", b.count) +
                   b.text + ")");
  }

  skew.store(virtualSkew() + (b.earliest - t));
}

// The next thread to run (round robin after the current one), or null when all
// have ended. When none can run but some wait for a timeout, the virtual clock
// jumps to the earliest; when none can run at all: deadlock.
Scheduler::Thread *Scheduler::pick() {
  bool fired = false; // the timer fired while no thread had a timeout

  for (;;) {
    double t = now();
    const Waits w = wakeThreads(t);

    if (Thread *th = nextReady())
      return th;

    const Blocked b = blockedThreads();

    if (!b.count && !w.host) {
      for (auto &th : order) {
        if (th->state != DONE && th->suspended) {
          throw Fail(EXIT_DEADLOCK, fmt("deadlock: thread %llu is suspended "
                                        "and no thread can resume it",
                                        (unsigned long long)th->id));
        }
      }

      return nullptr;
    }

    // The clock does not jump over the timer of setitimer: its signal may end a
    // wait.
    double timer = m.signals().nextTimer();

    if (!waitOutside(t, timer, b, w))
      advanceClock(t, timer, b, w, fired);
  }
}

// Clear the exclusive monitor (ldrex/strex, ldxr/stxr): the state that is saved
// with a thread holds it, and a store-exclusive after a switch must fail. Run a
// clrex from a page of its own.
void Scheduler::clearMonitor() {
  const ArchInfo &ai = m.arch();

  if (ai.x86 || m.options().native) {
    // x86: no exclusive monitor; native: the return from the signal clears it
    return;
  }

  Cpu &c = m.cpu();
  Fault f;
  uint64_t pc = c.reg(Reg::PC);

  if (ai.a64) {
    do { // Cpu::kick can end a run before the instruction
      c.setReg(Reg::PC, ClrexStub);
      c.run(ClrexStub, ClrexStub + 4, 0, 1, f);
    } while (c.reg(Reg::PC) == ClrexStub);

    c.setReg(Reg::PC, pc);
  } else {
    uint64_t cpsr = c.reg(Reg::CPSR);
    c.setReg(Reg::CPSR, cpsr & ~0x0600fc20ull); // ARM state, no IT block

    do {
      c.run(ClrexStub, ClrexStub + 4, 0, 1, f);
    } while (c.reg(Reg::PC) == ClrexStub);

    // Reg::PC carries the Thumb bit; this also clears the IT state of the CPSR
    c.setReg(Reg::PC, pc);
    // so restore the CPSR (IT state of a thread stopped inside an IT block)
    // last
    c.setReg(Reg::CPSR, cpsr);
  }
}

void Scheduler::switchTo(Thread *nxt) {
  Cpu &c = m.cpu();

  if (nxt != cur) {
    uint64_t ended = 0;

    if (cur->state != DONE) {
      clearMonitor();
      cur->ctx = c.contextSave();
    } else {
      if (cur == mainThread)
        mainThread = nullptr;

      for (size_t i = 0; i < order.size(); i++) {
        if (order[i].get() == cur) {
          ended = cur->id;
          order.erase(order.begin() + i);
          break;
        }
      }
    }

    if (!nxt->ctx) {
      startThread(nxt);
    } else {
      c.contextRestore(nxt->ctx);
      c.contextFree(nxt->ctx);
      nxt->ctx = nullptr;
    }

    cur = nxt;

    // not before: the loader still asks for the signals of the current thread
    if (ended)
      m.signals().threadGone(ended);
  }

  if (nxt->hasRet) {
    m.setRet(nxt->ret);
    nxt->hasRet = false;
  }
}

void Scheduler::deferCall() {
  deferred = switchAsked = true;
  m.cpu().stop();
}

void Scheduler::makeDeferredCall() {
  if (deferred) {
    deferred = false;
    cur->worker = m.callWorkers().start();
    cur->state = cur->worker ? IN_HOST : READY;
  }
}

bool Scheduler::afterRun(uint64_t pc, uint64_t &start, bool &extend) {
  (void)pc;
  start = curPc();

  if (switchAsked || (multi() && !rearm)) {
    // Preempted inside the C library: go on a bit, switch later. --native
    // cannot stop the thread when it leaves the library, and one that makes
    // calls all the time is nearly always seen where a stub returns: a call of
    // the program itself is safe to switch at.
    if (!switchAsked && !handlerStarts && inLibc(start) &&
        !(m.options().native && m.signals().atUserCall(start))) {
      extend = true;
      return true;
    }

    do {
      Thread *nxt = pick();

      if (!nxt) {
        m.exitStatus = 0;
        return false;
      } // every thread has ended

      switchTo(nxt);

      if (inHostCall()) {
        const bool ended = m.callWorkers().resume(cur->worker);

        if (ended) {
          cur->state = READY;

          if (!cur->written.empty())
            accessState(cur->written, true);
        }

        // A call that waits once more writes its result over the registers of
        // thread_set_state when it ends.
        cur->written.clear();
      }
    } while (inHostCall());

    start = curPc();
    return true;
  }

  // a thread was created: run again; otherwise the limit of a single thread
  return rearm;
}
