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
#include "debugger/gdb-protocol.h"
#include "debugger/gdb-stub.h"
#include "signals/signals.h"
#include <algorithm>
#include <cstring>

using namespace gdbproto;

GdbStub::GdbStub(Machine &m, int port) : m(m), port(port) { setupRegs(); }

void GdbStub::waitForDebugger() {
  connection.waitForDebugger(port);

  // The program stops before its first instruction.
  stopSig = 5;
  stopReason = nullptr;
  stopThread = m.scheduler().currentId();
  stopPending = true;
}

void GdbStub::forked() {
  // The child must not talk on the parent's connection, nor stop at the
  // parent's breakpoints.
  for (uint64_t a : breakpoints)
    m.cpu().setBreakpoint(a, false);

  breakpoints.clear();
  dropWatchpoints();
  stopPending = stepping = false;
  connection.closeSockets();
}

void GdbStub::exited(int status, int sig) {
  if (!active())
    return;

  connection.send(sig ? fmt("X%02x", sig & 0xff) : fmt("W%02x", status & 0xff));
  connection.closeSockets();
}

std::string GdbStub::stopReply(uint64_t thread) {
  bool current = thread == stopThread;
  std::string s = fmt("T%02xthread:%llx;", current ? stopSig : 0,
                      (unsigned long long)thread);

  if (threadList) {
    s += "threads:";
    bool first = true;

    for (uint64_t id : m.scheduler().threadIds()) {
      s += fmt(first ? "%llx" : ",%llx", (unsigned long long)id);
      first = false;
    }

    s += ";";
  }

  // GDB reads the list again (qXfer:libraries) when it sees this. LLDB asks for
  // the images at every stop itself (jGetLoadedDynamicLibrariesInfos); its
  // loading in the middle of the first stop would be lost.
  if (current && !lldb && imagesSignature() != imagesSeen) {
    imagesSeen = imagesSignature();
    s += "library:;";
  }

  if (current && stopReason && !strcmp(stopReason, "watchpoint")) {
    // The kind of the watchpoint that the access hit: a write is "watch", a
    // read "rwatch" or "awatch".
    const char *kind = "watch";

    if (watchType == 2) {
      kind = "awatch";

      for (auto &w : watchpoints) {
        if (std::get<2>(w) == 2 && std::get<0>(w) <= watchAddr &&
            watchAddr < std::get<0>(w) + std::get<1>(w)) {
          kind = "rwatch";
        }
      }
    }

    s += fmt("%s:%llx;", kind, (unsigned long long)watchAddr);
  } else if (current && stopReason) {
    if (!strcmp(stopReason, "breakpoint") && swbreak)
      s += "swbreak:;";

    s += std::string("reason:") + stopReason + ";";
  }

  return s;
}

void GdbStub::pollInterrupt() {
  GdbConnection::Poll got;
  char c;

  while ((got = connection.pollByte(c)) != GdbConnection::Poll::NOTHING) {
    if (got == GdbConnection::Poll::GONE) {
      // The debugger went away: the program runs on without it.
      for (uint64_t a : breakpoints)
        m.cpu().setBreakpoint(a, false);

      breakpoints.clear();
      dropWatchpoints();
      connection.closeSockets();
      return;
    }

    if (c == 3)
      interrupted = true;
  }
}

void GdbStub::beforeRun(uint64_t &start, uint64_t &count, uint64_t &timeoutUs) {
  if (!active())
    return;

  if (stopPending) {
    // Before the first run, the CPU has no pc yet. Later writing the same pc
    // would clear the IT state of 32-bit ARM.
    if (m.reg(Reg::PC) != start)
      m.cpu().setReg(Reg::PC, start);

    stopThread = m.scheduler().currentId();
    serve();
    start = m.reg(Reg::PC);

    if (!active())
      return;

    // A fault of faultLater that the debugger passes on goes to the program
    // now, as without a debugger.
    if (hasLaterFault) {
      hasLaterFault = false;

      if (resumeSig) {
        m.signals().faultLater(laterFault);
        m.signals().runLoopPoint(true);
        start = m.reg(Reg::PC);
      }
    }

    // The thread continues from the breakpoint it stopped at.
    m.cpu().skipBreakpointOnce(start &
                               (m.arch().kind == ARCH_ARM32 ? ~1ull : ~0ull));
  }

  if (stepping)
    count = 1;

  // Short runs, so that an interrupt (0x03) from the debugger is seen while the
  // program runs.
  const uint64_t slice = 200000;
  timeoutUs = timeoutUs ? std::min(timeoutUs, slice) : slice;
}

bool GdbStub::afterRun() {
  if (!active())
    return false;

  pollInterrupt();
  uint64_t hit = m.cpu().breakpointHit();
  bool stop = false;

  // A system call that blocked the thread or created one goes through the
  // scheduler first; a breakpoint that was not executed is hit again when the
  // thread runs.
  if (m.scheduler().pendingSwitch()) {
    if (stepping) {
      stepping = false;
      stopSig = 5;
      stopReason = "trace";
      stopPending = true; // reported in the thread that runs next
    }

    return false;
  }

  if (hasLaterFault) {
    stopSig = laterFault.sig;
    stopReason = nullptr; // the debugger names the signal
    stop = true;
  } else if (hit != ~0ull) {
    stopSig = 5;
    stopReason = "breakpoint";
    stop = true;
  } else if (m.cpu().watchpointHit(watchAddr, watchType)) {
    stopSig = 5;
    stopReason = "watchpoint";
    stop = true;
  } else if (stepping) {
    stopSig = 5;
    stopReason = "trace";
    stop = true;
  } else if (imagesStop) {
    stopSig = 5;
    stopReason = nullptr;
    stop = true;
  } else if (interrupted) {
    stopSig = 2;
    stopReason = "signal";
    stop = true;
  }

  if (stop) {
    stepping = interrupted = imagesStop = false;
    stopThread = m.scheduler().currentId();
    stopPending = true;
  }

  return stop;
}

bool GdbStub::fault(const Fault &f) {
  if (!active() || !f.sig)
    return false;

  stepping = interrupted = false;
  stopSig = f.sig;
  stopReason = nullptr; // the debugger names the signal
  stopThread = m.scheduler().currentId();
  stopPending = true;
  serve();
  return active() && resumeSig == 0;
}

bool GdbStub::faultLater(const Fault &f) {
  if (!active())
    return false;

  hasLaterFault = true;
  laterFault = f;
  m.cpu().stop();
  return true;
}

void GdbStub::serve() {
  stopPending = false;
  regThread = 0;

  // The first stop is the answer to "?", which the debugger sends first.
  if (stopSig && !firstStop)
    connection.send(stopReply(stopThread));

  firstStop = false;

  std::string p;

  while (active() && connection.readPacket(p)) {
    bool resume = false;

    if (!handle(p, resume))
      connection.send("");

    if (resume)
      return;
  }

  // The debugger went away: the program runs on without breakpoints.
  for (uint64_t a : breakpoints)
    m.cpu().setBreakpoint(a, false);

  breakpoints.clear();
  dropWatchpoints();
  stepping = false;
  resumeSig = 0;
  connection.closeSockets();
}

bool GdbStub::setBreakpoint(uint64_t addr, bool on) {
  auto it = std::find(breakpoints.begin(), breakpoints.end(), addr);

  if (on) {
    if (it == breakpoints.end()) {
      if (!m.cpu().setBreakpoint(addr, true))
        return false;

      breakpoints.push_back(addr);
    }
  } else if (it != breakpoints.end()) {
    m.cpu().setBreakpoint(addr, false);
    breakpoints.erase(it);
  }

  return true;
}

void GdbStub::dropWatchpoints() {
  for (auto &w : watchpoints) {
    m.cpu().setWatchpoint(std::get<0>(w), std::get<1>(w), std::get<2>(w),
                          false);
  }

  watchpoints.clear();
}

void GdbStub::imagesChanged() {
  if (active() && !lldb && imagesSignature() != imagesSeen) {
    imagesStop = true;
    m.cpu().stop();
  }
}
