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
#include "debugger/gdb-stub.h"
#include "signals/signals.h"
#include "support/color.h"
#include "support/terminal-settings.h"
#include <chrono>
#include <csignal>
#include <sys/time.h>
#include <unistd.h>

static double nowS() {
  using namespace std::chrono;
  return duration<double>(system_clock::now().time_since_epoch()).count();
}

static const char TimeLimit[] =
    " time limit reached while the loader waited in a host call\n";
static const std::string PlainTimeLimit = std::string("macho-run:") + TimeLimit;
// Built here: the signal handler may not allocate.
static const std::string ColoredTimeLimit =
    color::Style(true).error("macho-run:") + TimeLimit;

// --timeout is checked between the runs of the CPU and enforced inside a run by
// the CPU backend. Neither helps while the loader itself waits in a host call
// (a read from a pipe or terminal, waitpid), so a host timer ends the process a
// little later. It only runs the signal-safe part of the report.
// Async-signal-safe: write, color::enabled (tcgetattr), two constant strings,
// terminal::restore and _exit.
static void onWatchdog(int) {
  const std::string &msg = color::enabled() ? ColoredTimeLimit : PlainTimeLimit;

  ssize_t n = write(2, msg.data(), msg.size());

  (void)n;
  terminal::restore();
  _exit(EXIT_TIMEOUT);
}

// The timer does not survive a fork: a forked process arms it again.
void Machine::armWatchdog() {
  if (info.watchdogAt <= 0)
    return;

  struct sigaction sa;
  sa.sa_handler = onWatchdog;
  sigemptyset(&sa.sa_mask);
  sa.sa_flags = 0;
  sigaction(SIGALRM, &sa, nullptr);

  double left = info.watchdogAt - nowS();
  itimerval tv = {{0, 0},
                  {(time_t)left, (suseconds_t)((left - (time_t)left) * 1e6)}};

  if (left <= 0)
    tv.it_value = {0, 1};

  setitimer(ITIMER_REAL, &tv, nullptr);
}

// The exit status of a program with real threads. R: how it ended
// (Cpu::ThreadsResult).
int Machine::threadsResult(int r) {
  if (exitStatus >= 0)
    return exitStatus;

  if (r == Cpu::ALL_THREADS_ENDED)
    return 0;

  throw Fail(EXIT_TIMEOUT,
             fmt("time limit reached after %.1fs", nowS() - info.startedAt));
}

void Machine::endProcess(const std::function<int()> &result) {
  exitWith([&] { return threadsResult(result()); });
}

// Where an authentication fails, the CPU puts an error code into the upper bits
// of the pointer: 1 for the A keys and 2 for the B keys, at bit 61 of a code
// address and at bit 53 of a data address. Its use then faults because the
// address has more than 47 bits. A signed pointer that is used without
// authentication faults in the same way.
static std::string pointerFailure(const Fault &f) {
  const bool code = f.access == 3;
  const uint64_t upper = (code ? f.addr : f.addr & ~(0xffull << 56)) >> 47;
  const uint64_t error = code ? f.addr >> 61 : f.addr >> 53 & 7;

  if (!f.access || !upper)
    return "";

  if (upper == error << (code ? 14 : 6) && (error == 1 || error == 2)) {
    return fmt("pointer authentication failed: wrong signature (key %c%c) of "
               "the pointer to 0x%llx, ",
               code ? 'I' : 'D', error == 1 ? 'A' : 'B',
               (unsigned long long)(f.addr & ((1ull << 47) - 1)));
  }

  return "signed pointer used without authentication, or not a pointer: ";
}

#if HAVE_DYNARMIC
void Machine::threadFault(const Fault &f) {
  if (sigs->fault(f))
    return;

  const std::string prefix = mem().checksPointers() ? pointerFailure(f) : "";
  throw Fail(f.code, prefix + faultMessage(f) + ", " + where(), f.sig);
}
#endif

int Machine::execute(uint64_t entry) {
  const Options &a = args;

  // Execution ends only through exit/abort, a fault, the end of the last thread
  // or the time limit.
  uint64_t until = ai->reg64 ? ~0ull - 15 : 0xfffffff0ull;
  const double t0 = info.startedAt = nowS(),
               wall = a.timeout > 0 ? t0 + a.timeout : 0;
  uint64_t used = 0, start = entry;
  bool extend = false;

  if (wall) {
    // the normal checks get a second to end the run first
    info.watchdogAt = wall + 1.0;
    armWatchdog();
  }

  auto limit = [&]() {
    return Fail(EXIT_TIMEOUT,
                fmt("time or instruction limit reached after %.1fs, %s",
                    nowS() - t0, where().c_str()));
  };

  // every thread of the program runs on a host thread: nothing to schedule
  if (backend->realThreads()) {
    uint64_t left = 0;

    if (wall) {
      double s = (wall - nowS()) * 1000000;
      left = s > 1 ? (uint64_t)s : 1;
    }

    backend->library(sched->libcStart(), sched->libcEnd() - sched->libcStart());
    backend->runThreads(entry, left); // does not return
  }

  // A backend that can (Unicorn) ends a slice only outside the C library
  // itself. Not with --max-insns or a debugger (single steps), which have to
  // end the run inside it too.
  if (!a.maxInsns && !gdb && sched->libcStart() < sched->libcEnd())
    backend->keepRunningIn(sched->libcStart(), sched->libcEnd());

  for (;;) {
    // Single-threaded runs avoid Unicorn's instruction counter. When a slice
    // ends in non-reentrant libc code, poll again after a short extension.
    uint64_t count = 0;

    if (sched->multi()) {
      // The native runner reads COUNT as a time slice in microseconds.
      if (a.native)
        count = extend ? std::max(a.sliceUs / 10, 50) : a.sliceUs;
      else
        count = extend ? 200 : (uint64_t)a.slice;
    }

    if (a.maxInsns && !a.native) {
      if (used >= a.maxInsns)
        throw limit();

      count = count ? std::min(count, a.maxInsns - used) : a.maxInsns - used;
    }

    uint64_t timeout = 0;
    if (wall) {
      double left = (wall - nowS()) * 1000000;

      if (left <= 0)
        throw limit();

      timeout = (uint64_t)left;
    }

    if (gdb)
      gdb->beforeRun(start, count, timeout);

    sched->clearFlags();
    extend = false;
    Fault f;

    if (!backend->run(start, until, timeout, count, f)) {
      uint64_t pc;

      if (backend->takeRestart(pc)) {
        start = pc;
        continue;
      }

      if (mem().checksPointers())
        f.text = pointerFailure(f) + f.text;

      if (gdb && gdb->fault(f)) { // the debugger discards the signal
        start = reg(Reg::PC);
        continue;
      }

      if (sigs->fault(f)) { // a handler of the program takes it
        start = reg(Reg::PC);
        continue;
      }

      throw Fail(f.code, faultMessage(f) + ", " + where(), f.sig);
    }

    if (exitStatus >= 0)
      break;

    sched->makeDeferredCall();

    // a stop for the debugger, in the thread that ran
    if (gdb && gdb->afterRun()) {
      // A step over the sigreturn call ends here, before runLoopPoint.
      sigs->completeReturn();
      start = reg(Reg::PC);
      continue;
    }

    // A sigreturn and the signals of the thread that ran, before the scheduler
    // may switch to another one.
    bool signal = !sched->inHostCall() && sigs->runLoopPoint(true);

    if (exitStatus >= 0)
      break;

    used += count;
    uint64_t pc = reg(Reg::PC); // with the Thumb bit on ARM32

    // A single thread runs until a limit, or until the loader interrupts it for
    // a signal (an interruption can also come late, after the signal was
    // taken).
    bool atLimit = (wall && nowS() >= wall) ||
                   (a.maxInsns && !a.native && used >= a.maxInsns);

    if (!sched->afterRun(pc, start, extend) &&
        (exitStatus >= 0 || (!signal && atLimit))) {
      break; // the time or instruction limit of a single thread
    }

    sigs->runLoopPoint(false); // the signals of the thread that runs next
    start = reg(Reg::PC);

    if (exitStatus >= 0)
      break;
  }

  if (exitStatus < 0)
    throw limit();

  return exitStatus;
}
