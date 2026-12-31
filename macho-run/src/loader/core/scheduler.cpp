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

// The thread scheduler: block/wake, virtual time, deadlock detection (122),
// clrex between threads and the preemption rule for __mrunlibc. See
// core/scheduler.h.
#include <algorithm>
#include <chrono>
#include <thread>
#include <time.h>
#include "core/scheduler.h"
#include "core/machine.h"
#include "guest/darwin-errors.h"
#include "macho/macho.h"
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
  return ts.tv_sec + ts.tv_nsec / 1e9 + skew;
}

uint64_t Scheduler::curPc() {
  return m.cpu().reg(Reg::PC); // ARM32: includes the Thumb bit
}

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

// The next thread to run (round robin after the current one), or null when all
// have ended. When none can run but some wait for a timeout, the virtual clock
// jumps to the earliest; when none can run at all: deadlock.
Scheduler::Thread *Scheduler::pick() {
  bool fired = false; // the timer fired while no thread had a timeout

  for (;;) {
    double t = now();
    bool sigWaits = false, interrupted = false, sharedWaits = false,
         hostWaits = false;

    for (auto &th : order) {
      uint32_t word;
      hostWaits |= th->state == IN_HOST && !CallWorkers::answered(th->worker);

      if (th->state == BLOCKED && th->shared) {
        sharedWaits = true;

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
        sigWaits = true;

        if (!interrupted && m.signals().takesSignal(th->id)) {
          interrupted = true;
          th->state = READY;
          th->hasRet = true;
          th->ret = 3;
        }
      }
    }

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

    size_t cnt = 0;
    bool dl = false;
    double earliest = 0;
    std::string w;

    for (auto &th : order) {
      if (th->state != BLOCKED)
        continue;

      w += (cnt++ ? ", " : "") + fmt("thread %llu waits at 0x%llx",
                                     (unsigned long long)th->id,
                                     (unsigned long long)th->key);
      if (th->hasDeadline && (!dl || th->deadline < earliest)) {
        dl = true;
        earliest = th->deadline;
      }
    }

    if (!cnt && !hostWaits) {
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

    // It does not jump at all while a child process runs: the program may wait
    // for it, by polling or for SIGCHLD. The same while a thread waits for a
    // word in shared memory, which another process may change. A program that
    // has a parent here or has started a process may poll for one that is not
    // its child (a lock file of a sibling), so its short waits take their time.
    // And not while a thread waits in the host.
    const double next = dl && timer > 0 ? std::min(timer, earliest)
                        : dl            ? earliest
                                        : timer;

    const bool polls =
        next - t <= 0.101 && m.syscalls().childProcesses().otherProcesses();

    if (sharedWaits || hostWaits
            ? next <= 0 || next > t
            : next > t &&
                  (polls || m.syscalls().childProcesses().childRunning())) {
      double left = sharedWaits ? 0.0005 : 0.05;

      if (next > 0)
        left = std::min(left, next - t);

      if (sigWaits || hostWaits) {
        m.signals().waitHost(left, sigWaits, [&] {
          return std::any_of(order.begin(), order.end(), [](const ThreadP &th) {
            return th->state == IN_HOST && !th->suspended &&
                   CallWorkers::answered(th->worker);
          });
        });
      } else {
        std::this_thread::sleep_for(std::chrono::duration<double>(left));
      }

      continue;
    }

    // for example the SIGCHLD of a child that has just ended
    if (sigWaits && m.signals().hostSignalArrived())
      continue;

    if (timer > 0 && (dl ? timer < earliest : !fired)) {
      if (timer > t)
        skew += timer - t;

      fired = !dl;
      m.signals().fireTimer();
      continue;
    }

    if (!dl && sigWaits && m.signals().hostSignalsPossible()) {
      // a signal from the host can end a wait
      m.signals().waitHost(0.05, true, [] { return false; });
      continue;
    }

    if (!dl) {
      throw Fail(EXIT_DEADLOCK,
                 fmt("deadlock: all %zu threads are blocked (", cnt) + w + ")");
    }

    skew += earliest - t;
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

// Set the registers of a thread that has not run yet: the initial state, so all
// other registers are cleared.
void Scheduler::startThread(Thread *th) {
  Cpu &c = m.cpu();
  const ArchInfo &ai = m.arch();
  c.contextRestore(initial);
  uint64_t top = (th->stack + th->size) & ~15ull;

  // i386 (cdecl): a zero return address, then the arguments; esp + 4 is 16 byte
  // aligned, as after a call.
  if (ai.kind == ARCH_I386) {
    uint32_t frame[4] = {0, (uint32_t)th->fn, (uint32_t)th->arg, 0};
    m.mem().mustWrite(top - 20, frame, sizeof frame);
    c.setReg(Reg::SP, top - 20);
    c.setReg(Reg::PC, th->entry);
    return;
  }

  c.setReg(Reg::ARG0, th->fn);
  c.setReg(Reg::ARG1, th->arg);

  if (ai.x86) {
    // as after a call: the (zero) return address is at [rsp]
    m.mem().writeWord(top - 8, 0, 8);
    c.setReg(Reg::SP, top - 8);
    c.setReg(Reg::PC, th->entry);
    return;
  }

  c.setReg(Reg::SP, top);
  if (!ai.a64)
    c.setReg(Reg::LR, 0);

  // ARM32: bit 0 of the entry (Thumb) goes to the CPSR through setReg
  c.setReg(Reg::PC, m.mem().stripPointer(th->entry));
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

// thread_suspend, thread_resume, thread_get_state (it returns the number of
// registers or the negative Mach kernel result) and thread_set_state. With real
// threads the CPU does it. Otherwise another thread has a saved context (or has
// not started); its registers are read and written by loading the context into
// the CPU for a moment.
void Scheduler::control(uint64_t op, uint64_t id, uint64_t buf, uint64_t size) {
  Cpu &c = m.cpu();
  const int width = m.arch().a64 ? 8 : m.arch().ws; // of a register in BUF
  std::vector<uint64_t> v;

  if (op == 3) {
    if (size > 64) {
      m.setRet(darwin::MACH_INVALID_ARGUMENT);
      return;
    }

    for (uint64_t i = 0; i < size; i++)
      v.push_back(m.mem().readWord(buf + i * width, width));
  }

  auto returnState = [&] {
    const size_t n = std::min<size_t>(v.size(), (size_t)size);

    for (size_t i = 0; i < n; i++)
      m.mem().writeWord(buf + i * width, v[i], width);

    m.setRet(n);
  };

  if (c.realThreads()) {
    int k = op == 0   ? c.suspendThread(id)
            : op == 1 ? c.resumeThread(id)
            : op <= 3 ? c.accessThread(id, v, op == 3)
                      : darwin::MACH_INVALID_ARGUMENT;

    if (op != 2)
      m.setRet(k);
    else if (k != darwin::MACH_SUCCESS)
      m.setRet(-(int64_t)k);
    else
      returnState();

    return;
  }

  Thread *th = nullptr;

  for (auto &t : order)
    if (t->id == id && t->state != DONE)
      th = t.get();

  if (!th) {
    m.setRet(op == 2 ? -(int64_t)darwin::MACH_INVALID_ARGUMENT
                     : darwin::MACH_INVALID_ARGUMENT);
    return;
  }

  switch (op) {
  case 0: // thread_suspend
    th->suspended++;
    m.setRet(darwin::MACH_SUCCESS);

    if (th == cur) { // it stops until another thread resumes it
      switchAsked = true;
      c.stop();
    }

    return;

  case 1: // thread_resume
    if (!th->suspended) {
      m.setRet(darwin::MACH_FAILURE);
      return;
    }

    th->suspended--;
    m.setRet(darwin::MACH_SUCCESS);
    return;

  case 2:
  case 3: {
    const bool put = op == 3;
    // the program sees lr without a signature, which stays unless the program
    // changes lr
    auto access = [&] {
      std::vector<uint64_t> now = c.threadState();

      if (put) {
        if (m.arch().a64 && v.size() > LR)
          v[LR] = keepSignature(m.mem(), now[LR], v[LR]);

        c.setThreadState(v);
      } else {
        v = now;

        if (m.arch().a64)
          v[LR] = m.mem().stripPointer(v[LR]);
      }
    };

    if (th == cur) {
      access();
    } else {
      // Load the context of the thread, read or change it, and put the running
      // thread's back.
      Cpu::Context mine = c.contextSave();

      if (th->ctx)
        c.contextRestore(th->ctx);
      else
        startThread(th);

      access();

      if (put) {
        Cpu::Context fresh = c.contextSave();

        if (th->ctx)
          c.contextFree(th->ctx);

        th->ctx = fresh;
      }

      c.contextRestore(mine);
      c.contextFree(mine);
    }

    if (!put) {
      returnState();
      return;
    }

    m.setRet(darwin::MACH_SUCCESS);
    return;
  }

  default:
    m.setRet(darwin::MACH_INVALID_ARGUMENT);
    return;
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
    if (!switchAsked && inLibc(start) &&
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

      if (inHostCall() && m.callWorkers().resume(cur->worker))
        cur->state = READY;
    } while (inHostCall());

    start = curPc();
    return true;
  }

  // a thread was created: run again; otherwise the limit of a single thread
  return rearm;
}

std::vector<uint64_t> Scheduler::threadIds() const {
  std::vector<uint64_t> v;

  for (auto &t : order)
    if (t->state != DONE)
      v.push_back(t->id);

  if (v.empty())
    v.push_back(1);

  return v;
}

bool Scheduler::withThread(uint64_t id, const std::function<void()> &fn) {
  if (!cur || cur->id == id) {
    fn();
    return true;
  }

  Thread *th = nullptr;

  for (auto &t : order)
    if (t->id == id && t->state != DONE)
      th = t.get();

  if (!th)
    return false;

  Cpu &c = m.cpu();
  Cpu::Context mine = c.contextSave();

  if (th->ctx) {
    c.contextRestore(th->ctx);
    c.contextFree(th->ctx);
  } else {
    startThread(th);
  }

  fn();
  th->ctx = c.contextSave();
  c.contextRestore(mine);
  c.contextFree(mine);
  return true;
}

bool Scheduler::selectThread(uint64_t id) {
  if (!cur || cur->id == id)
    return true;

  for (auto &t : order) {
    if (t->id == id && t->state == READY) {
      switchTo(t.get());
      return true;
    }
  }

  return false;
}
