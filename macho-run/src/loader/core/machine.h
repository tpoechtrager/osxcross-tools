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

#ifndef OSXCROSS_MACHO_RUN_CORE_MACHINE_H
#define OSXCROSS_MACHO_RUN_CORE_MACHINE_H

// One program run: architecture setup, the stack, the process and file system
// calls, faults.

#include <cerrno>
#include "core/call-workers.h"
#include "core/scheduler.h"
#include "cpu/cpu.h"
#include "debugger/gdb-stub.h"
#include "core/options.h"
#include "macho/loader.h"
#include "signals/signals.h"
#include "syscalls/syscalls.h"

// The program sees registers without signatures (signal frames,
// thread_get_state). NOW: the value of the register, NEXT: what the program
// sets it to. The signature stays when the address does.
inline uint64_t keepSignature(const Memory &m, uint64_t now, uint64_t next) {
  return next == m.stripPointer(now) ? now : next;
}

class Machine : public CpuHandler {
public:
  explicit Machine(const Options &o)
      : args(o), sched(*this), calls(*this), sigs(*this) {}

  int run(); // the exit status of the program; throws Fail

  void shutdown() { // the loader gives up: end the helper
    if (backend)
      backend->shutdown();
  }
  void interrupt(int intno) override;
  bool trapFault(const Fault &f) override { return sigs.fault(f); }
#if HAVE_DYNARMIC
  void threadFault(const Fault &f) override;
#endif
  void trapPoint(bool afterCall) override { sigs.threadPoint(afterCall); }

  void threadGone(uint64_t id) override { sigs.threadGone(id); }

  uint32_t signalMask() override { return sigs.mask(); }

  [[noreturn]] void endProcess(const std::function<int()> &result) override;
  std::string faultMessage(const Fault &f) override;

  // Runs PROGRAM, whose result is the exit status, and ends the process as
  // main() does.
  [[noreturn]] void exitWith(const std::function<int()> &program);

  void syscallInsn() override { calls.dispatch(); }

  void callOfChild(int fd) override { calls.callOfChild(fd); }

  std::vector<uint64_t> saveRanges() override { return calls.saveRanges(); }

  void loadRanges(const std::vector<uint64_t> &words) override {
    calls.loadRanges(words);
  }

  // For the scheduler and the runners.
  Cpu &cpu() { return *backend; }

  Memory &mem() { return *backend; }

  const ArchInfo &arch() const { return *ai; }

  bool arm64e() const { // the program
    return progCpu == CpuTypeArm64 && (progSub & 0xffffff) == CpuSubtypeArm64e;
  }

  void setRet(int64_t v) {
    backend->setReg(Reg::RESULT, (uint64_t)v & ai->mask);
  }

  std::string where();

  const Options &options() const { return args; }

  Signals &signals() { return sigs; }

  Syscalls &syscalls() { return calls; }

  CallWorkers &callWorkers() { return workers; }

  int exitStatus = -1; // set by exit/abort

  // The trace log (--trace), or null: stderr or the file of --trace=FILE. The
  // loader opens the file itself; the guest never sees its descriptor.
  FILE *traceOut = nullptr;
  void openTrace();

  // The debugger (--gdb), or null.
  std::unique_ptr<GdbStub> gdb;

private:
  friend class Syscalls;
  friend class DescriptorCalls;
  friend class Scheduler;
  friend class Signals;
  friend class Kqueues;
  friend class GdbStub;
  friend class CallWorkers;
  Options args;
  const ArchInfo *ai = nullptr;
  std::unique_ptr<Cpu> backend;
  Scheduler sched;
  CallWorkers workers{*this};
  Syscalls calls;
  // after backend: its thread uses the CPU until it ends
  Signals sigs;
  // dyld-linked programs: dlopen and friends at run time
  std::unique_ptr<DynLoader> dyld;
  // wall clock time (seconds) at which the program started
  double startedAt = 0;
  // wall clock time (seconds) at which the host timer ends the process
  double watchdogAt = 0;
  // For the debugger: the C library image of a dyld-linked program, the image
  // of a static one (path, mach header), and the CPU type and subtype of the
  // program.
  std::string libPath;
  // The absolute path of the program as it was started, for
  // _NSGetExecutablePath.
  std::string executablePath;
  uint64_t libHeader = 0;
  uint32_t progCpu = 0, progSub = 0;

  void notePtrauth(const std::string &reason);
  bool checkPointers(const Bytes &image, std::string &reason);
  uint64_t prepareProgram(const Bytes &image, const CpuModel &model);
  int execute(uint64_t entry);
  int threadsResult(int r);
  void armWatchdog();
  ArchKind selectArchitecture(const Bytes &image, const CpuModel &model);
  void checkHostCpu(const Bytes &image);
  void setupArch(ArchKind k);

  uint64_t reg(Reg r) { return backend->reg(r); }

  void installProcessStubs(const SymMap &syms);
  uint64_t buildStack(const std::vector<std::string> &argv,
                      const std::vector<std::string> &envp);
};

#endif // OSXCROSS_MACHO_RUN_CORE_MACHINE_H
