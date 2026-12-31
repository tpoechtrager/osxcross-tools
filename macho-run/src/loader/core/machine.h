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
#include "driver/options.h"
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

  int exitStatus = -1; // set by exit/abort

  // A host call that can block runs with the lock of the loader state released
  // (real threads), or while other green threads run (CallWorkers). PROMPT: it
  // may take long, but waits for no other process.
  struct HostWait {
    explicit HostWait(Machine &m, bool prompt = false) : m(m) {
      if (CallWorkers::onWorker()) {
        m.callWorkers.waitBegins();
      } else {
        if (!prompt)
          m.cpu().watchProgram();

        m.cpu().hostWait(true);
      }
    }

    ~HostWait() {
      if (CallWorkers::onWorker())
        m.callWorkers.waitEnds();
      else
        m.cpu().hostWait(false);
    }

    Machine &m;
  };

  // A host call that can take long, or blocks and is not interrupted by signals
  // of the guest. CALL must not use the state of the loader.
  template <class F>
  auto unlocked(F call, bool prompt = true) -> decltype(call()) {
    HostWait w(*this, prompt);
    return call();
  }

  // The N bytes of the program at ADDR for a host call that runs unlocked.
  // WRITE: the call fills them.
  class HostBuffer {
  public:
    HostBuffer(Memory &m, uint64_t addr, size_t n, bool write)
        : m(m), addr(addr), n(n), p(m.pin(addr, n, write)) {
      if (!p) {
        copy = Bytes(n);
        ok = write || m.read(addr, copy.mutableData(), n);
      }
    }

    ~HostBuffer() {
      if (p)
        m.unpin(p, n);
    }

    HostBuffer(const HostBuffer &) = delete;

    // False: EFAULT, the program has no such memory.
    bool valid() const { return ok; }

    uint8_t *data() { return p ? p : copy.mutableData(); }

    // The call has written the first K bytes. False: EFAULT.
    bool filled(size_t k) { return p || !k || m.store(addr, copy.data(), k); }

  private:
    Memory &m;
    uint64_t addr;
    size_t n;
    uint8_t *p;
    Bytes copy;
    bool ok = true;
  };

  // A host call that can block and that a signal of the guest interrupts (see
  // Signals::interruptCall). Returns 0 with R the result of CALL, or the result
  // of the guest call when a signal ended the wait. With green threads, the
  // system call starts again on a worker: nothing may have changed before this.
  template <class R, class F>
  int64_t blockingCall(bool restartable, R &r, F call) {
    calls.beforeWait();

    // A signal that waited for the thread to leave the C library ends the call
    // before it can block.
    if (int64_t g = sigs.interruptCall(restartable))
      return g;

    for (;;) {
      int e;

      {
        HostWait unlocked(*this);
        sigs.hostCallBegin();

        if (sigs.descriptorClosed()) {
          r = -1;
          e = EBADF;
        } else {
          r = call();
          e = errno;
        }

        sigs.hostCallEnd();
      }

      if (r < 0 && sigs.descriptorClosed())
        e = EBADF;

      errno = e;

      if (!(r < 0 && e == EINTR))
        return 0;

      if (int64_t g = sigs.interruptCall(restartable))
        return g;
    }
  }

  // The same for a call that also exists without waiting (TRYCALL). Green
  // threads try that first.
  template <class R, class F, class T>
  int64_t blockingCall(bool restartable, R &r, F call, T tryCall) {
    if (calls.cooperative()) {
      r = tryCall();

      if (r >= 0 || (errno != EAGAIN && errno != EWOULDBLOCK &&
                     errno != EACCES && errno != ENOMSG)) {
        return 0;
      }
    }

    return blockingCall(restartable, r, call);
  }

  // A blocking transfer of TOTAL bytes. A signal that another thread takes can
  // cut the host call short; CALL(DONE) then transfers the rest. A signal for
  // this thread ends the transfer with what it has, in N, as on Darwin.
  template <class F>
  int64_t blockingTransfer(ssize_t &n, size_t total, F call) {
    n = 0;

    for (;;) {
      ssize_t k = 0;
      const int64_t g = blockingCall(true, k, [&] { return call((size_t)n); });

      if (g)
        return n ? 0 : g;

      if (k < 0) {
        if (!n)
          n = k;

        return 0;
      }

      n += k;

      if (!k || (size_t)n >= total || !sigs.callInterrupted())
        return 0;
    }
  }

  // A host call that does not wait. It keeps its result R when the thread has a
  // signal to take; the handler runs before the guest call returns, or without
  // TAKESIGNAL later, outside the C library.
  template <class R, class F>
  void promptCall(R &r, F call, bool takeSignal = true) {
    r = unlocked(call);
    int e = errno;

    if (takeSignal)
      sigs.interruptCall(true);

    errno = e;
  }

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
  CallWorkers callWorkers{*this};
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
