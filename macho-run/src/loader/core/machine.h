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

// Machine, one run of a program: it starts the program (machine-start.cpp,
// program.cpp, stack.cpp), runs it (execute.cpp), answers its CPU
// (interrupt.cpp, CpuHandler) and owns the parts that the upper layers
// implement, which it only declares here.

#include <cerrno>
#include "core/call-workers.h"
#include "core/options.h"
#include "core/program-info.h"
#include "cpu/cpu.h"
#include "macho/loader.h"

class GdbStub;
class Scheduler;
class Signals;
class Syscalls;

// The program sees registers without signatures (signal frames,
// thread_get_state). NOW: the value of the register, NEXT: what the program
// sets it to. The signature stays when the address does.
inline uint64_t keepSignature(const Memory &m, uint64_t now, uint64_t next) {
  return next == m.stripPointer(now) ? now : next;
}

// main() makes the one object of the process and never destroys it (exitWith
// ends the process). With real threads, several threads of the loader use it;
// the lock of the loader state, which the CPU runner holds around the calls
// into CpuHandler, protects it. With green threads, one thread at a time does.
class Machine : public CpuHandler {
public:
  // --- The run ---

  explicit Machine(const Options &o);
  ~Machine() override;

  int run(); // the exit status of the program; throws Fail

  void shutdown() { // the loader gives up: end the helper
    if (backend)
      backend->shutdown();
  }
  void interrupt(int intno) override;
  bool trapFault(const Fault &f) override;
#if HAVE_DYNARMIC
  void threadFault(const Fault &f) override;
#endif
  void trapPoint(bool afterCall) override;

  void threadGone(uint64_t id) override;

  uint32_t signalMask() override;

  [[noreturn]] void endProcess(const std::function<int()> &result) override;
  std::string faultMessage(const Fault &f) override;

  // Runs PROGRAM, whose result is the exit status, and ends the process as
  // main() does.
  [[noreturn]] void exitWith(const std::function<int()> &program);

  void syscallInsn() override;

  void callOfChild(int fd) override;

  std::vector<uint64_t> saveRanges() override;

  void loadRanges(const std::vector<uint64_t> &words) override;

  // --- The program and its parts ---

  // The CPU runner and the memory of the program, which are one object. Only
  // after setupArch (see hasCpu).
  Cpu &cpu() { return *backend; }

  Memory &mem() { return *backend; }

  const ArchInfo &arch() const { return *ai; }

  bool arm64e() const { // the program
    return info.cpuType == CpuTypeArm64 &&
           (info.cpuSubtype & 0xffffff) == CpuSubtypeArm64e;
  }

  // Puts V into the result register of the current thread.
  void setRet(int64_t v) {
    backend->setReg(Reg::RESULT, (uint64_t)v & ai->mask);
  }

  std::string where(); // pc, lr or sp and the thread, for messages

  const ProgramInfo &programInfo() const { return info; }

  const Options &options() const { return args; }

  Signals &signals() { return *sigs; }

  Syscalls &syscalls() { return *calls; }

  CallWorkers &callWorkers() { return workers; }

  Scheduler &scheduler() { return *sched; }

  // --- For the upper layers ---

  // The loader of a dyld-linked program, or null.
  DynLoader *dynLoader() { return dyld.get(); }

  uint64_t reg(Reg r) { return backend->reg(r); }

  bool hasCpu() const { return backend != nullptr; }

  // This process is a child that the program has forked.
  void markGuestChild() { args.guestChild = true; }

  // Arms the host timer of --time-limit.
  void armWatchdog();

  // --- End, trace and debugger ---

  int exitStatus = -1; // set by exit/abort

  // The trace log (--trace), or null: stderr or the file of --trace=FILE. The
  // loader opens the file itself; the program never sees its descriptor.
  FILE *traceOut = nullptr;
  void openTrace();

  // The debugger (--gdb), or null.
  std::unique_ptr<GdbStub> gdb;

private:
  // The order of the members is the order in which they are destroyed,
  // backwards: what uses the CPU stands after 'backend'.
  Options args;
  const ArchInfo *ai = nullptr;
  std::unique_ptr<Cpu> backend;
  std::unique_ptr<Scheduler> sched;
  CallWorkers workers{*this};
  std::unique_ptr<Syscalls> calls;
  // after backend: its thread uses the CPU until it ends
  std::unique_ptr<Signals> sigs;
  // dyld-linked programs: dlopen and friends at run time
  std::unique_ptr<DynLoader> dyld;
  ProgramInfo info;

  void notePtrauth(const std::string &reason);
  bool checkPointers(const Bytes &image, std::string &reason);
  uint64_t prepareProgram(const Bytes &image, const CpuModel &model);
  int execute(uint64_t entry);
  int threadsResult(int r);
  ArchKind selectArchitecture(const Bytes &image, const CpuModel &model);
  void checkHostCpu(const Bytes &image);
  void setupArch(ArchKind k);

  void installProcessStubs(const SymMap &syms);
  uint64_t buildStack(const std::vector<std::string> &argv,
                      const std::vector<std::string> &envp);
};

#endif // OSXCROSS_MACHO_RUN_CORE_MACHINE_H
