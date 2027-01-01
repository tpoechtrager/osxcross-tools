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

// Running translated code with real threads, and the system calls that do not
// need the loader.
#include "dynarmic.h"
#include "guest/call-numbers.h"
#include <algorithm>
#include <csignal>
#include <cerrno>
#include <ctime>
#include <linux/futex.h>
#include <sched.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace dynarmic {
// Waits while the word at ADDR is VALUE, for at most US microseconds, or
// without a limit if US is ~0. The result of the system call, or the negative
// errno. Not a private futex: another process can have the page.
long DynarmicCpu::futexWait(uint64_t addr, uint32_t value, uint64_t us) {
  timespec ts = {(time_t)(us / 1000000), (long)(us % 1000000 * 1000)};
  const long k = syscall(SYS_futex, base + addr, FUTEX_WAIT, value,
                         us == ~0ull ? nullptr : &ts, nullptr, 0);
  return k < 0 ? -errno : k;
}

// mrun_fwait and mrun_fwait_sig: waits while the word at A0 is A1, for at most
// A2 microseconds. BYSIGNAL: a signal ends the wait too.
DynarmicCpu::Stop DynarmicCpu::waitCall(Thread &t, bool bySignal, uint64_t a0,
                                        uint64_t a1, uint64_t a2) {
  A64::Jit &jit = t.jit();
  if (a0 >= ArenaSize) {
    jit.SetRegister(0, 0);
    return Stop::NONE;
  }

  // -1 means no time limit, also as a 32-bit number.
  const uint64_t us = ilp32 && a2 == 0xffffffff ? ~0ull : a2;
  long k;

  t.waiting = true;

  if (bySignal) {
    t.bySignal = true;
    // Most waits for a mutex end within microseconds: they do without the
    // calls for the signal mask.
    const uint64_t first = std::min<uint64_t>(us, 100);
    k = futexWait(a0, (uint32_t)a1, first);

    if (k == -ETIMEDOUT) {
      sigset_t pending;
      sigpending(&pending);
      const bool interrupted = sigismember(&pending, wakeSignal()) == 1;
      blockWakeSignal(false); // a pending one is delivered here

      if (interrupted)
        k = -EINTR;
      else if (us > first)
        k = futexWait(a0, (uint32_t)a1, us == ~0ull ? us : us - first);

      blockWakeSignal(true);
    }
  } else {
    k = futexWait(a0, (uint32_t)a1, us);
  }

  t.bySignal = false;
  t.waiting = false;

  if (bySignal && k == -EINTR)
    return Stop::CALL;

  // a bad address ends the wait as well
  const uint64_t result = k == -ETIMEDOUT ? 1 : k == -EAGAIN ? 2 : 0;

  if (t.stopped) { // another thread looks at the registers now
    t.result = result;
    t.hasResult = true;
    return Stop::HELD;
  }

  jit.SetRegister(0, result);
  return Stop::NONE;
}

// The system calls that do not need the loader. Stop::None: the thread goes on.
DynarmicCpu::Stop DynarmicCpu::localCall(Thread &t) {
  A64::Jit &jit = t.jit();
  // arm64_32: the upper half of an argument register is undefined.
  auto arg = [&](size_t n) -> uint64_t {
    return ilp32 ? (uint32_t)jit.GetRegister(n) : jit.GetRegister(n);
  };
  const uint64_t number = jit.GetRegister(16), a0 = arg(0), a1 = arg(1);

  t.waitReturnPc = number == guest::Call::THREAD_WAIT ||
                           number == guest::Call::THREAD_WAIT_SIGNAL ||
                           number == guest::Call::WAIT
                       ? jit.GetPC()
                       : 0;

  switch (number) {
  // mrun_fwait(address, value, microseconds or -1): 0 woken, 1 timeout, 2 other
  // value
  case guest::Call::THREAD_WAIT:
  // the same, and a signal ends it. The loader then says whether the program
  // has one.
  case guest::Call::THREAD_WAIT_SIGNAL:
    return waitCall(t, number == guest::Call::THREAD_WAIT_SIGNAL, a0, a1,
                    arg(2));

  // mrun_fwake(address, n or -1): the number woken
  case guest::Call::THREAD_WAKE: {
    const int64_t n = ilp32 ? (int32_t)a1 : (int64_t)a1;
    const long k = a0 >= ArenaSize
                       ? 0
                       : syscall(SYS_futex, base + a0, FUTEX_WAKE,
                                 n < 0 || n > 0x7fffffff ? 0x7fffffff : (int)n,
                                 nullptr, nullptr, 0);
    jit.SetRegister(0, k < 0 ? 0 : (uint64_t)k);
    return Stop::NONE;
  }

  case guest::Call::THREAD_YIELD:
    sched_yield();
    return Stop::NONE;

  // mrun_clock(kind): nanoseconds of the Linux clock KIND
  case guest::Call::CLOCK: {
    timespec ts;
    const bool ok = a0 < 4 && clock_gettime((clockid_t)a0, &ts) == 0;
    jit.SetRegister(
        0, ok ? (uint64_t)ts.tv_sec * 1000000000 + (uint64_t)ts.tv_nsec : 0);
    return Stop::NONE;
  }

  case guest::Call::THREAD_EXIT:
    return Stop::EXITED;
  }

  return Stop::CALL;
}

// Runs code of the program until the loader is needed, without the lock.
DynarmicCpu::Stop DynarmicCpu::go(Thread &t) {
  A64::Jit &jit = t.jit();

  for (;;) {
    t.trap = Stop::NONE;
    const HaltReason why = jit.Run();

    if (t.fault)
      return Stop::FAULTED;

    if (t.trap == Stop::CALL) {
      const Stop s = localCall(t);

      if (s != Stop::NONE)
        return s;
    } else if (t.trap != Stop::NONE) {
      return t.trap;
    }

    if (Dynarmic::Has(why, CodeFull))
      return Stop::CACHE_FULL;

    if (Dynarmic::Has(why, Interruption) && !leaveAlone(t))
      return Stop::INTERRUPTED;
  }
}
} // namespace dynarmic
