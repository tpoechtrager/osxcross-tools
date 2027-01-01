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

#ifndef OSXCROSS_MACHO_RUN_CPU_CPU_HANDLER_H
#define OSXCROSS_MACHO_RUN_CPU_CPU_HANDLER_H

// What a runner of the CPU reports to the loader.

#include "support/error.h"
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

struct Fault { // a CPU fault that ended a run
  int code;
  std::string text;
  // the Darwin signal of the fault (0: none, the program ends)
  int sig = 0;
  int sigCode = 0;   // its si_code
  uint64_t addr = 0; // its si_addr
  // the memory access of a SIGSEGV or SIGBUS: 1 read, 2 write, 3 instruction
  // fetch, 0 not known
  int access = 0;
};

// What the CPU runner calls back.
class CpuHandler {
public:
  virtual ~CpuHandler() {}

  // A CPU exception or system call trap (svc: 2). Throws Fail to end the run;
  // the runner passes it on.
  virtual void interrupt(int intno) = 0;

  // What to report for a fault that ends the program.
  virtual std::string faultMessage(const Fault &f) { return f.text; }

  // The instruction `syscall` of x86_64.
  virtual void syscallInsn() { throw Fail(EXIT_INTERNAL, "syscallInsn"); }

  // Real threads: a fault of the current thread. True when a signal handler of
  // the program takes it.
  virtual bool trapFault(const Fault &f) {
    (void)f;
    return false;
  }

  // Real threads: the current thread continues after a system call (AFTER_CALL)
  // or an interruption.
  virtual void trapPoint(bool afterCall) { (void)afterCall; }

#if HAVE_DYNARMIC
  // Real threads: the current thread cannot go on because of F. A signal
  // handler of the program takes it, or it throws Fail with the message about
  // it.
  virtual void threadFault(const Fault &f) = 0;
#endif

  // The child of a vfork (Cpu::vforkProcess) has made a system call that
  // changes the mappings: run it with the registers of the child. FD: the file
  // that the call maps, -1: the child has no such descriptor.
  virtual void callOfChild(int fd) { (void)fd; }

  // The address ranges in use by mmap and the like, for a fork in the child of
  // a vfork.
  virtual std::vector<uint64_t> saveRanges() { return {}; }

  virtual void loadRanges(const std::vector<uint64_t> &words) { (void)words; }

  // Real threads: thread ID has ended, and no new thread has its number
  // yet.
  virtual void threadGone(uint64_t id) = 0;

  // Real threads: the signal mask of the current thread of the program.
  virtual uint32_t signalMask() { return 0; }

  // Real threads: the program has ended, and this process ends on the current
  // thread, whichever it is. RESULT returns a Cpu::ThreadsResult or throws
  // Fail.
  [[noreturn]] virtual void endProcess(const std::function<int()> &result) = 0;
};

#endif // OSXCROSS_MACHO_RUN_CPU_CPU_HANDLER_H
