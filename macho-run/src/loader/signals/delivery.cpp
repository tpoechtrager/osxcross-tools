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
#include "signals/numbers.h"
#include "signals/signals.h"
#include "core/scheduler.h"
#include "support/terminal-settings.h"
#include "syscalls/system/mach-session.h"
#include "syscalls/syscalls.h"
#include <pthread.h>
#include <signal.h>
#include <sys/resource.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif
#include <unistd.h>

using namespace signums;

bool Signals::inLibc(uint64_t pc) { return m.scheduler().inLibc(pc); }

// Whether PC is where a system call returns in its stub; NUM is then the number
// of the call.
bool Signals::afterStubCall(uint64_t pc, uint64_t &num) {
  const ArchInfo &ai = m.arch();
  if (ai.x86 && ai.ws == 4) { // movl $num, %eax; int $0x80
    uint8_t b[7];

    if (!m.mem().read(pc - 7, b, 7) || b[0] != 0xb8 || b[5] != 0xcd ||
        b[6] != 0x80) {
      return false;
    }

    num = b[1] | b[2] << 8 | b[3] << 16 | (uint64_t)b[4] << 24;
  } else if (ai.x86) { // movl $num, %eax; movq %rcx, %r10; syscall
    uint8_t b[10];

    if (!m.mem().read(pc - 10, b, 10) || b[0] != 0xb8 || b[8] != 0x0f ||
        b[9] != 0x05) {
      return false;
    }

    num = b[1] | b[2] << 8 | b[3] << 16 | (uint64_t)b[4] << 24;
  } else {
    uint32_t insn = 0;

    if ((pc & 1) || !m.mem().read((pc & ~1ull) - 4, &insn, 4) ||
        insn != (ai.a64 ? 0xd4001001u : 0xef000080u)) {
      return false; // not after svc #0x80 (the stubs are ARM code)
    }

    num = m.reg(Reg::NUMBER) &
          0xffffffff; // the stubs leave the number in x16 or r12
  }

  return true;
}

// Whether PC is where a system call of the program returns, not one of the C
// library: the stub holds no state of the library, so the thread can be
// preempted there.
bool Signals::atUserCall(uint64_t pc) {
  uint64_t num;
  return afterStubCall(pc, num) && !inLibc(returnAddress());
}

// Whether a signal from outside may interrupt the thread at PC: outside the C
// library, or where a system call that waits returns (a futex wait, wait4), as
// Darwin interrupts such calls too. Not after sigsuspend: its handler runs
// before the call returns -EINTR (and a run after a result of 1 would leave it
// waiting). Elsewhere in the C library the handler could find its locks held.
bool Signals::asyncOk(uint64_t pc) {
  uint64_t num;

  if (!inLibc(pc))
    return true;

  if (!afterStubCall(pc, num))
    return false;

  // A wait that a handler with SA_RESTART interrupted is repeated (-NET_RETRY):
  // the repeated call takes the signal and ends with EINTR, or restarts after
  // the handler.
  if (num == guest::Call::WAIT &&
      (int32_t)m.reg(Reg::RESULT) == -(int32_t)Retry)
    return false;

  return num == guest::Call::THREAD_WAIT ||
         num == guest::Call::THREAD_WAIT_SIGNAL || num == guest::Call::WAIT;
}

// Where the system call stub returns to: the caller, which tells whether the
// call came from the C library.
uint64_t Signals::returnAddress() {
  if (m.arch().x86) {
    // The i386 stubs push four registers before they trap.
    uint64_t r = 0;
    const int ws = m.arch().ws;
    m.mem().read(m.reg(Reg::SP) + (ws == 4 ? 16 : 0), &r, ws);
    return r;
  }

  return m.reg(Reg::LR);
}

void Signals::collectHost() {
  uint32_t b = hostPending.exchange(0);
  uint32_t moved = 0;
  dropReaped();

  for (int s = 1; s < SIGNAL_COUNT; s++) {
    // xnu sends no SIGCHLD to a parent with SA_NOCLDWAIT; Linux does.
    if (b & bit(s) && !discarded(s) &&
        !(s == D_CHLD && (chldFlags & D_SA_NOCLDWAIT))) {
      moved |= bit(s);
      procPending |= bit(s);
      procInfo[s] = Info();
      procInfo[s].code = hostInfo[s].code;
      procInfo[s].pid = hostInfo[s].pid;
      procInfo[s].uid = hostInfo[s].uid;
      procInfo[s].status = hostInfo[s].status;
    }
  }

  // Green threads look at the pending signals of all when they switch.
  if (moved && m.cpu().realThreads())
    kickTakers(moved);
}

// SIGNALS are now pending for the process, and the timer thread only repeats
// its interruptions for hostPending and kickIds. The thread that has collected
// them may block them, or go on to wait in a call of the host, while those that
// can take them wait in the helper. So a thread that does not block them is
// interrupted until it has.
void Signals::kickTakers(uint32_t signals) {
  std::lock_guard<std::mutex> l(tmu);
  bool added = false;

  for (auto &kv : threads) {
    if (!(signals & ~kv.second.mask))
      continue;

    signals &= kv.second.mask;
    kickIds.insert(kv.first);
    added = true;
  }

  if (!added)
    return;

  startWatcher();
  urgent = true;
  wake();
}

// Darwin drops a signal that is ignored, by SIG_IGN or by a default action that
// ignores it, also when it is blocked; SIGCONT is kept (p_sigignore in xnu's
// setsigvec).
bool Signals::discarded(int sig) {
  if (sig == D_KILL || sig == D_STOP)
    return false;

  switch (sig) {
  case D_URG:
  case D_CHLD:
  case D_IO:
  case D_WINCH:
  case D_INFO:
    return act[sig].handler <= 1;
  }

  return act[sig].handler == 1;
}

void Signals::raiseProc(int sig, const Info &i) {
  // Darwin counts signals sent to the process, even blocked or ignored ones
  Kqueues::noteSignal(sig);
  Kqueues::notify();

  if (discarded(sig))
    return;

  procPending |= bit(sig);
  procInfo[sig] = i;
}

// A write to a pipe or socket that nothing reads: the loader ignores SIGPIPE
// itself, so the calls fail with EPIPE and this sends the signal that Darwin's
// kernel sends.
void Signals::sigpipe() {
  Thread &t = cur();
  Info i;
  i.pid = getpid();
  i.uid = getuid();
  raiseThread(t, D_PIPE, i);
  t.sync = true;
}

void Signals::raiseThread(Thread &t, int sig, const Info &i) {
  if (discarded(sig))
    return;

  t.pending |= bit(sig);
  t.info[sig] = i;
}

void Signals::abortProgram() {
  act[D_ABRT] = Action();
  defaultAction(D_ABRT);
}

void Signals::defaultAction(int sig) {
  switch (sig) {
  case D_URG:
  case D_CONT:
  case D_CHLD:
  case D_IO:
  case D_WINCH:
  case D_INFO:
    return;

  // The loader stops by the same signal (the host's default action), so that
  // the parent sees which one, and the helper of --native with it. A signal to
  // the thread itself stops it before pthread_kill returns.
  case D_STOP:
  case D_TSTP:
  case D_TTIN:
  case D_TTOU: {
    int hs = toHost(sig);

    m.cpu().signalHelper(SIGSTOP);
    terminal::suspend(); // the shell gets the terminal as it was

    if (sig != D_STOP)
      signal(hs, SIG_DFL);

    pthread_kill(pthread_self(), hs);

    if (sig != D_STOP)
      setHostAction(sig);

    terminal::resume();
    m.cpu().signalHelper(SIGCONT);

    return;
  }
  }

  // The loader ends by the signal itself, so that a waiting parent sees it. No
  // core file of the loader.
  fflush(nullptr);
  m.shutdown();
  m.syscalls().childProcesses().reportTimes();
  machSessionCleanup();
  terminal::restore();
  int hs = toHost(sig);

  if (hs) {
    rlimit r = {0, 0};
    setrlimit(RLIMIT_CORE, &r);
#ifdef __linux__
    // a core_pattern that pipes to a program ignores the limit of 0, and sets
    // the core bit
    prctl(PR_SET_DUMPABLE, 0);
#endif
    if (hs != SIGABRT || abortIgnored)
      signal(hs, SIG_DFL);

    sigset_t s;
    sigemptyset(&s);
    sigaddset(&s, hs);
    pthread_sigmask(SIG_UNBLOCK, &s, nullptr);
    // To this thread: it takes the signal before pthread_kill returns. The
    // timer thread could take one to the process, and _exit below would win.
    pthread_kill(pthread_self(), hs);
  }

  _exit(128 + sig);
}

// Delivers the first pending signal that the thread does not block. ASYNC: the
// thread was interrupted from outside, or a system call returns; at a PC where
// asyncOk refuses, the signal waits and the thread is interrupted again later.
// INTERRUPTION: the thread is here because it was interrupted.
bool Signals::deliverPending(Thread &t, bool async, uint64_t pc,
                             bool interruption) {
  bool delivered = false;

  for (;;) {
    uint32_t ready = (procPending | t.pending) & ~t.mask;

    if (!ready)
      return delivered;

    if (async && !asyncOk(pc)) {
      std::lock_guard<std::mutex> l(tmu);
      const bool first = kickIds.insert(curId()).second;
      refused |= ready;
      m.cpu().holdSignal(curId(), t.seen);
      startWatcher();

      if (interruption)
        interrupted(true);

      if (interruption || first) // the thread of the timer waits until then
        wake();

      return delivered;
    }

    if (interruption) {
      std::lock_guard<std::mutex> l(tmu);
      interrupted(false);
      interruption = false;
    }

    int sig = __builtin_ctz(ready) + 1;
    Info i;
    refused &= ~bit(sig);

    if (t.pending & bit(sig)) {
      i = t.info[sig];
      t.pending &= ~bit(sig);
    } else {
      i = procInfo[sig];
      procPending &= ~bit(sig);
    }

    if (sig == D_KILL || sig == D_STOP || act[sig].handler == 0) {
      defaultAction(sig);

      if (m.exitStatus >= 0)
        return delivered;

      continue;
    }

    if (act[sig].handler == 1)
      continue;

    // As xnu's bsd_ast, every signal that can be taken now gets its frame, each
    // on top of the one before: the last handler runs first, and its sigreturn
    // starts the handler below it.
    deliver(t, sig, i);
    delivered = true;
    async = false;
  }
}

bool Signals::fault(const Fault &f) {
  if (!f.sig)
    return false;

  Thread &t = cur();
  const Action &a = act[f.sig];

  if ((t.mask & bit(f.sig)) || a.handler <= 1) {
    // Darwin ends a program whose fault is blocked or ignored, too
    return false;
  }

  Info i;
  i.code = f.sigCode;
  i.addr = f.addr;
  i.fault = true;
  i.access = f.access;

  // Darwin on arm64 reports a fetch from memory without execute permission as
  // SIGBUS with si_code 1 (BUS_ADRALN).
  if (m.arch().a64 && f.access == 3 && f.sig == D_BUS)
    i.code = 1;

  return deliver(t, f.sig, i);
}

void Signals::faultLater(const Fault &f) {
  Thread &t = cur();
  t.hasFault = true;
  t.fault = f;
  stopped = true;
#if HAVE_DYNARMIC
  // dynarmic: the thread has stopped, and threadPoint follows
  if (m.cpu().realThreads())
    return;
#endif
  m.cpu().stop();
}

// The current thread may have taken a signal: no more interruptions for threads
// that have none left to take.
void Signals::settle(Thread &t) {
  masksChanged();

  if (!((procPending | t.pending) & ~t.mask)) {
    std::lock_guard<std::mutex> l(tmu);

    for (auto it = kickIds.begin(); it != kickIds.end();) {
      auto th = threads.find(*it);
      const bool ready =
          th != threads.end() &&
          ((procPending | th->second.pending) & ~th->second.mask);

      if (ready) {
        ++it;
      } else {
        m.cpu().holdSignal(*it, 0);
        it = kickIds.erase(it);
      }
    }

    if (refused && kickIds.empty())
      refused = 0;
  }
}

// A thread other than the current one has a signal that it could take:
// interrupt it until the loader gets it, at once if the current one cannot take
// the signal.
void Signals::checkOthers() {
  const uint64_t id = curId();

  for (auto &kv : threads) {
    const uint32_t ready = (procPending | kv.second.pending) & ~kv.second.mask;

    if (kv.first != id && ready) {
      std::lock_guard<std::mutex> l(tmu);

      if (!kickIds.insert(kv.first).second)
        continue;

      startWatcher();

      if (ready & ~refused)
        urgent = true;

      wake();
      return;
    }
  }
}

void Signals::completeReturn() {
  // The sigreturn, and the delivery of what it unblocks: the debugger then
  // stops at the start of that handler.
  if (cur().returnUc)
    runLoopPoint(true);
}

bool Signals::runLoopPoint(bool beforeSwitch) {
  bool was = stopped.exchange(false);
  Thread &t = cur();

  if (t.hasFault) {
    t.hasFault = false;
    Fault f = t.fault;

    if (!fault(f))
      throw Fail(f.code, m.faultMessage(f) + ", " + m.where(), f.sig);

    return true;
  }

  collectHost();

  if (t.returnUc)
    sigreturn(t);

  bool sync = t.sync;
  t.sync = false;

  // Before the switch the thread may have blocked; the scheduler then sets its
  // result register when it resumes, so only its own signals (raise, kill, an
  // unblocked mask) are delivered here.
  if (sync || !beforeSwitch)
    deliverPending(t, !sync, m.reg(Reg::PC), was);

  if (t.hasSaved) { // sigsuspend without a delivered signal
    t.mask = t.savedMask;
    t.hasSaved = false;
  }

  settle(t);
  checkOthers();
  return was;
}

void Signals::threadPoint(bool afterCall) {
  Thread &t = cur();
#if HAVE_DYNARMIC
  if (t.hasFault) {
    t.hasFault = false;
    m.threadFault(Fault(t.fault));
    return;
  }
#endif
  t.seen = m.cpu().signalNumber();
  collectHost();
  bool sync = t.sync;
  t.sync = false;

  uint64_t pc = afterCall ? returnAddress() : m.reg(Reg::PC);
  deliverPending(t, !sync, pc, !afterCall);

  if (t.hasSaved) {
    t.mask = t.savedMask;
    t.hasSaved = false;
  }

  settle(t);
  checkOthers();
}

// After a system call (Unicorn and green threads): stop the run when the thread
// has a signal to take now.
void Signals::afterCall() {
  if (m.cpu().realThreads())
    return; // threadPoint follows

  Thread &t = cur();
  collectHost();

  bool ready = ((procPending | t.pending) & ~t.mask) != 0;

  if (t.returnUc || t.sync || (ready && !inLibc(returnAddress()))) {
    t.sync = true;
    stopped = true;
    m.cpu().stop();
  }
}
