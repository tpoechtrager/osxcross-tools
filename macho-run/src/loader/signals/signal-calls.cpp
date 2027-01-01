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
#include "guest/darwin-errors.h"
#include "syscalls/syscalls.h"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <signal.h>
#include <unistd.h>

using namespace signums;

bool Signals::isCall(uint64_t num) {
  switch (num) {
  case guest::Call::KILL:
  case guest::Call::SIG_ACTION:
  case guest::Call::SIG_PROC_MASK:
  case guest::Call::SIG_PENDING:
  case guest::Call::SIG_ALT_STACK:
  case guest::Call::SET_ITIMER:
  case guest::Call::GET_ITIMER:
  case guest::Call::SIG_SUSPEND:
  case guest::Call::SIG_RETURN:
  case guest::Call::PTHREAD_KILL:
  case guest::Call::PTHREAD_SIG_MASK:
  case guest::Call::SIG_WAIT:
    return true;
  }

  return false;
}

void Signals::sysSigaction(uint64_t signal, uint64_t action,
                           uint64_t oldAction) {
  const ArchInfo &ai = m.arch();
  Memory &mem = m.mem();
  const int ws = ai.ws;

  int sig = (int)signal;

  // also a query, as xnu
  if (sig <= 0 || sig >= SIGNAL_COUNT || sig == D_KILL || sig == D_STOP) {
    m.setRet(-darwin::INVALID_ARGUMENT);
    return;
  }

  uint8_t b[16] = {};

  if (oldAction) {
    // The flags as xnu reports them: not SA_RESETHAND, and SA_NOCLDSTOP and
    // SA_NOCLDWAIT of the process for SIGCHLD only.
    uint32_t fl = act[sig].flags &
                  (D_SA_ONSTACK | D_SA_RESTART | D_SA_NODEFER | D_SA_SIGINFO);

    if (sig == D_CHLD)
      fl |= chldFlags;

    memcpy(b, &act[sig].handler, ws);
    memcpy(b + ws, &act[sig].mask, 4);
    memcpy(b + ws + 4, &fl, 4);

    if (!mem.store(oldAction, b, ws + 8)) {
      m.setRet(-darwin::BAD_ADDRESS);
      return;
    }
  }

  if (action) {
    if (!mem.read(action, b, ws + 8)) {
      m.setRet(-darwin::BAD_ADDRESS);
      return;
    }

    Action a;
    memcpy(&a.handler, b, ws);
    memcpy(&a.mask, b + ws, 4);
    memcpy(&a.flags, b + ws + 4, 4);
    a.mask &= ~Unblockable;
    act[sig] = a;

    if (a.handler > 1)
      tramp = m.mem().stripPointer(m.reg(Reg::ARG3) & ai.mask);

    if (sig == D_CHLD) { // SIG_IGN implies SA_NOCLDWAIT
      chldFlags =
          (a.flags & D_SA_NOCLDSTOP) |
          (a.flags & D_SA_NOCLDWAIT || a.handler == 1 ? D_SA_NOCLDWAIT : 0);
    }

    // discards what is pending
    if (discarded(sig) || (sig == D_CONT && a.handler == 0)) {
      procPending &= ~bit(sig);

      for (auto &kv : threads)
        kv.second.pending &= ~bit(sig);
    }

    setHostAction(sig);
  }

  m.setRet(0);
}

void Signals::sysSigprocmask(Thread &t, uint64_t how, uint64_t set,
                             uint64_t oldSet) {
  Memory &mem = m.mem();

  uint32_t old = t.mask, s = 0;

  if (set) {
    if (!mem.read(set, &s, 4)) {
      m.setRet(-darwin::BAD_ADDRESS);
      return;
    }

    if (how == 1) {
      t.mask |= s;
    } else if (how == 2) {
      t.mask &= ~s;
    } else if (how == 3) {
      t.mask = s;
    } else {
      m.setRet(-darwin::INVALID_ARGUMENT);
      return;
    }

    t.mask &= ~Unblockable;
  }

  if (oldSet)
    mem.store(oldSet, &old, 4); // Darwin ignores a failure

  if (t.mask != old) {
    masksChanged();
    // a signal that is no longer blocked arrives before the call returns
    t.sync = true;
  }

  m.setRet(0);
}

void Signals::sysSigpending(Thread &t, uint64_t set) {
  Memory &mem = m.mem();

  uint32_t s = procPending | t.pending;

  collectHost();
  s = procPending | t.pending;
  m.setRet(mem.store(set, &s, 4) ? 0 : -darwin::BAD_ADDRESS);
}

void Signals::sysKill(Thread &t, uint64_t process, uint64_t signal) {
  int32_t pid = (int32_t)process;
  int sig = (int)signal;

  if (sig < 0 || sig >= SIGNAL_COUNT) {
    m.setRet(-darwin::INVALID_ARGUMENT);
    return;
  }

  // 0 and -1 (the process group, every process) only reach this process.
  if (pid == getpid() || pid == 0 || pid == -1) {
    if (sig) {
      Info i;
      i.pid = getpid();
      i.uid = getuid();
      raiseProc(sig, i);
      t.sync = true;
    }

    m.setRet(0);
    return;
  }

  int hs = toHost(sig);

  if (sig && !hs) {
    m.setRet(-darwin::INVALID_ARGUMENT);
    return;
  }

  m.setRet(kill(pid, hs) == 0 ? 0 : -processError(errno));
}

void Signals::sysPthreadKill(Thread &t, uint64_t thread, uint64_t signal) {
  int sig = (int)signal;

  if (sig < 0 || sig >= SIGNAL_COUNT) {
    m.setRet(-darwin::INVALID_ARGUMENT);
    return;
  }

  if (sig) {
    auto it = threads.find(thread);

    if (it == threads.end()) { // it has just ended
      m.setRet(-darwin::NO_PROCESS);
      return;
    }

    Info i;
    i.pid = getpid();
    i.uid = getuid();
    Thread &to = it->second;
    const bool pending = to.pending & bit(sig);
    raiseThread(to, sig, i);

    if (&to == &t) {
      t.sync = true;
    } else {
      std::lock_guard<std::mutex> l(tmu);
      startWatcher();
      kickIds.insert(thread);

      if (!pending)
        urgent = true;

      wake();
    }
  }

  m.setRet(0);
}

void Signals::sysSigaltstack(Thread &t, uint64_t stack, uint64_t oldStack) {
  const ArchInfo &ai = m.arch();
  Memory &mem = m.mem();
  const int ws = ai.ws;

  uint64_t sp = m.reg(Reg::SP) & ai.mask;
  bool onAlt =
      t.altSize && !(t.altFlags & D_SS_DISABLE) && sp - t.altSp < t.altSize;
  uint8_t b[24] = {};

  if (oldStack) {
    uint32_t fl = t.altFlags | (onAlt ? D_SS_ONSTACK : 0);
    memcpy(b, &t.altSp, ws);
    memcpy(b + ws, &t.altSize, ws);
    memcpy(b + 2 * ws, &fl, 4);

    if (!mem.store(oldStack, b, 2 * ws + 4)) {
      m.setRet(-darwin::BAD_ADDRESS);
      return;
    }
  }

  if (stack) {
    uint64_t ssp = 0, size = 0;
    uint32_t fl = 0;

    if (!mem.read(stack, b, 2 * ws + 4)) {
      m.setRet(-darwin::BAD_ADDRESS);
      return;
    }

    memcpy(&ssp, b, ws);
    memcpy(&size, b + ws, ws);
    memcpy(&fl, b + 2 * ws, 4);

    if (onAlt) {
      m.setRet(-darwin::NOT_PERMITTED);
      return;
    }

    if (fl & ~(uint32_t)D_SS_DISABLE) {
      m.setRet(-darwin::INVALID_ARGUMENT);
      return;
    }

    if (!(fl & D_SS_DISABLE) && size < D_MINSIGSTKSZ) {
      m.setRet(-darwin::NO_MEMORY);
      return;
    }

    t.altSp = ssp;
    t.altSize = size;
    t.altFlags = fl;
  }

  m.setRet(0);
}

void Signals::sysItimer(Thread &t, uint64_t num, uint64_t which, uint64_t arg1,
                        uint64_t arg2) {
  const ArchInfo &ai = m.arch();
  Memory &mem = m.mem();
  const int ws = ai.ws;

  if (which > 2) {
    m.setRet(-darwin::INVALID_ARGUMENT);
    return;
  }

  // ITIMER_VIRTUAL counts the user time of the program, ITIMER_PROF its user
  // and system time. struct itimerval: it_interval, it_value; struct timeval:
  // tv_sec (a word), tv_usec (4 bytes).
  const uint64_t tv = ws == 8 ? 16 : 8;
  uint64_t outAddr = num == guest::Call::GET_ITIMER ? arg1 : arg2;
  std::lock_guard<std::mutex> l(tmu);

  if (which != 0)
    useCpuTime(m.cpu().hostPid());

  double &at = which ? cpuAt[which - 1] : timerAt;
  double &interval = which ? cpuInterval[which - 1] : timerInterval;
  const double clock = which ? cpuNow(which == 1) : now();

  if (outAddr) {
    double left = at > 0 ? std::max(at - clock, 1e-6) : 0;
    uint8_t b[32] = {};
    uint64_t isec = (uint64_t)interval, lsec = (uint64_t)left;
    uint32_t iu = (uint32_t)((interval - isec) * 1e6),
             lu = (uint32_t)((left - lsec) * 1e6);
    memcpy(b, &isec, ws);
    memcpy(b + ws, &iu, 4);
    memcpy(b + tv, &lsec, ws);
    memcpy(b + tv + ws, &lu, 4);

    if (!mem.store(outAddr, b, 2 * tv)) {
      m.setRet(-darwin::BAD_ADDRESS);
      return;
    }
  }

  if (num == guest::Call::SET_ITIMER && arg1) {
    uint8_t b[32] = {};

    if (!mem.read(arg1, b, 2 * tv)) {
      m.setRet(-darwin::BAD_ADDRESS);
      return;
    }

    int64_t isec = 0, vsec = 0;
    uint32_t iu, vu;
    memcpy(&isec, b, ws);
    memcpy(&iu, b + ws, 4);
    memcpy(&vsec, b + tv, ws);
    memcpy(&vu, b + tv + ws, 4);

    if (ws == 4) {
      isec = (int32_t)isec;
      vsec = (int32_t)vsec;
    }

    if (isec < 0 || vsec < 0 || iu >= 1000000 || vu >= 1000000) {
      m.setRet(-darwin::INVALID_ARGUMENT);
      return;
    }

    double value = vsec + vu / 1e6;
    interval = isec + iu / 1e6;
    at = value > 0 ? clock + value : 0;

    if (at > 0)
      startWatcher();

    wake();
    // the signal of a timer that fired before this call arrives before it
    // returns
    t.sync = true;
  }

  m.setRet(0);
}

void Signals::syscall(uint64_t num) {
  const ArchInfo &ai = m.arch();
  const uint64_t r0 = m.reg(Reg::ARG0) & ai.mask,
                 r1 = m.reg(Reg::ARG1) & ai.mask,
                 r2 = m.reg(Reg::ARG2) & ai.mask;
  Thread &t = cur();

  switch (num) {
  // sigaction(sig, act, oact, trampoline): struct sigaction of Darwin
  case guest::Call::SIG_ACTION:
    sysSigaction(r0, r1, r2);
    return;

  case guest::Call::SIG_PROC_MASK:
  // (how, set, oset): SIG_BLOCK 1, SIG_UNBLOCK 2, SIG_SETMASK 3
  case guest::Call::PTHREAD_SIG_MASK:
    sysSigprocmask(t, r0, r1, r2);
    return;

  case guest::Call::SIG_PENDING: // sigpending(set)
    sysSigpending(t, r0);
    return;

  // kill(pid, sig): the own process, or another one on the host
  case guest::Call::KILL:
    sysKill(t, r0, r1);
    return;

  case guest::Call::PTHREAD_KILL: // pthread_kill(thread number, sig)
    sysPthreadKill(t, r0, r1);
    return;

  // sigreturn(uc). With real threads the registers are restored in the call:
  // thread_set_state of another thread can follow at once, while the thread is
  // suspended at the end of the call. Else runLoopPoint restores them.
  case guest::Call::SIG_RETURN:
    t.returnUc = r0;

    if (m.cpu().realThreads()) {
      sigreturn(t);
      t.sync = true; // a signal that the handler left pending arrives now
    }

    return;

  // sigaltstack(ss, oss): stack_t of Darwin (ss_sp, ss_size, ss_flags)
  case guest::Call::SIG_ALT_STACK:
    sysSigaltstack(t, r0, r1);
    return;

  case guest::Call::SET_ITIMER:
  // (which, new, old) and (which, cur): ITIMER_REAL, ITIMER_VIRTUAL,
  // ITIMER_PROF
  case guest::Call::GET_ITIMER:
    sysItimer(t, num, r0, r1, r2);
    return;

  // sigsuspend(mask): -EINTR after a handler, 1: nothing arrived, ask again
  case guest::Call::SIG_SUSPEND:
    sysSigsuspend(t, (uint32_t)r0);
    return;

  case guest::Call::SIG_WAIT:
    sysSigwait(t, (uint32_t)r0);
    return;
  }
}
