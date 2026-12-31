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

#ifndef OSXCROSS_MACHO_RUN_CPU_CPU_H
#define OSXCROSS_MACHO_RUN_CPU_CPU_H

// The CPU runner interface. The backends share register roles and guest memory
// operations.

#include <functional>
#include <memory>
#include <sys/types.h>
#include <vector>
#include "cpu/memory.h"
#include "guest/arch.h"
#include "support/darwin-errors.h"

// Registers by role; each runner maps them to its own register numbers per
// architecture.
enum class Reg {
  PC,
  LR,
  SP,
  FP,
  NUMBER, // system call number (x16, r12, rax)
  ARG0,
  ARG1,
  ARG2,
  ARG3,
  ARG4,
  ARG5,   // arguments
  RESULT, // result
  CPSR    // ARM32 only
};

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
  // the guest takes it.
  virtual bool trapFault(const Fault &f) {
    (void)f;
    return false;
  }

  // Real threads: the current thread continues after a system call (AFTER_CALL)
  // or an interruption.
  virtual void trapPoint(bool afterCall) { (void)afterCall; }

#if HAVE_DYNARMIC
  // Real threads: the current thread cannot go on because of F. A signal
  // handler of the guest takes it, or it throws Fail with the message about it.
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

  // Real threads: guest thread ID has ended, and no new thread has its number
  // yet.
  virtual void threadGone(uint64_t id) = 0;

  // Real threads: the signal mask of the current guest thread.
  virtual uint32_t signalMask() { return 0; }

  // Real threads: the program has ended, and this process ends on the current
  // thread, whichever it is. RESULT returns a Cpu::ThreadsResult or throws
  // Fail.
  [[noreturn]] virtual void endProcess(const std::function<int()> &result) = 0;
};

struct CpuOptions {
  std::string model; // processor model (--cpu), e.g. "max"
  bool checkAlign = false;
};

// The index of lr in Cpu::threadState of arm64 and arm64_32.
enum { LR = 30 };

class Cpu : public Memory {
public:
  typedef void *Context;
  virtual uint64_t reg(Reg r) = 0;
  virtual void setReg(Reg r, uint64_t v) = 0;

  virtual uint64_t regRawLr() { return reg(Reg::LR); }

  // start state of the architecture: enable FP and SIMD and so on
  virtual void initState() = 0;

  // The program is an arm64e one: check the signatures of its pointers from now
  // on. False when the runner cannot.
  virtual bool enablePtrauth() { return false; }

  // The program is an arm64e one that runs with unsigned pointers: its
  // instructions of pointer authentication must do nothing.
  virtual void disablePtrauth() {}

  // i386 and x86_64: the base of %gs of the current thread (Darwin's thread
  // data). False if the runner has none.
  virtual bool setThreadPointer(uint64_t base) {
    (void)base;
    return false;
  }
  virtual void stop() = 0; // end the current run() (from a handler)

  // From another thread of the loader: interrupt the program soon, so that the
  // loader can deliver a signal.
  virtual void kick() {}

  // From the thread of the CPU, before the first kick(): the runs must notice
  // kick() from now on.
  virtual void allowKicks() {}

  // The same for the guest thread ID only, where the runner can tell its
  // threads apart (real threads).
  virtual void kickThread(uint64_t id) {
    (void)id;
    kick();
  }

  // Signal frames: the general registers in the order of Darwin's thread state.
  // arm64: x0-x28, fp, lr, sp, pc, cpsr; ARM: r0-r12, sp, lr, pc (without the
  // Thumb bit), cpsr; x86_64: rax, rbx, rcx, rdx, rdi, rsi, rbp, rsp, r8-r15,
  // rip, rflags, cs, fs, gs; i386: eax, ebx, ecx, edx, edi, esi, ebp, esp, ss,
  // eflags, eip, cs, ds, es, fs, gs. A register that the runner cannot read is
  // 0, and writing it has no effect.
  virtual std::vector<uint64_t> threadState() = 0;
  virtual void setThreadState(const std::vector<uint64_t> &v) = 0;

  // Run from START until UNTIL, at most TIMEOUT_US microseconds (0: no limit)
  // and COUNT instructions (0: no limit). Returns false with F filled when a
  // fault ended the run. A Fail of the handler is rethrown.
  virtual bool run(uint64_t start, uint64_t until, uint64_t timeoutUs,
                   uint64_t count, Fault &f) = 0;

  // Code in [LO, HI) is not to be interrupted by the end of COUNT: a run that
  // reaches COUNT there goes on to the first instruction outside (the part of
  // the C library that the scheduler never preempts). LO == HI: no such range.
  // A backend that returns false leaves it to the caller, which then runs again
  // in short steps.
  virtual bool keepRunningIn(uint64_t, uint64_t) { return false; }

  // arm64_32: the run stopped on a fetch from an address above 4 GB that has a
  // mapped low half.
  virtual bool takeRestart(uint64_t &pc) {
    (void)pc;
    return false;
  }

  // Real threads (the native runner without --green-threads): every guest
  // thread runs on a host thread. The loader then does not schedule; runThreads
  // serves the threads until the program ends, which ends this process
  // (CpuHandler::endProcess).
  virtual bool realThreads() const { return false; }

  // Whether other threads of the program run while the current one is in the
  // loader.
  virtual bool threadsRun() const { return false; }

  // The host process that runs the guest code when it is not the loader itself
  // (the helper of --native), or 0.
  virtual int hostPid() const { return 0; }

  enum ThreadsResult { PROGRAM_EXIT, ALL_THREADS_ENDED, TIME_LIMIT };

  // Real threads: the C library, inside which a thread takes no signal from
  // outside. After holdSignal with the number of the last signal, an
  // interruption has no effect on the thread there, until newSignal() (from any
  // thread) counts the next signal. Number 0 ends it as well.
  virtual void library(uint64_t start, uint64_t size) {
    (void)start;
    (void)size;
  }

  virtual void newSignal() {}

  virtual uint32_t signalNumber() const { return 0; }

  virtual void holdSignal(uint64_t id, uint32_t number) {
    (void)id;
    (void)number;
  }

  // Run the program from START. PROGRAM_EXIT: it called exit or abort
  // (Machine::exitStatus is set).
  [[noreturn]] virtual void runThreads(uint64_t start, uint64_t timeoutUs) {
    (void)start;
    (void)timeoutUs;
    throw Fail(EXIT_INTERNAL, "runThreads is not supported");
  }

  // Start a thread that runs at PC with stack pointer SP and the arguments A0
  // and A1. Returns a Darwin errno, 0 for success.
  virtual int spawnThread(uint64_t pc, uint64_t sp, uint64_t a0, uint64_t a1,
                          uint64_t id) {
    (void)pc;
    (void)sp;
    (void)a0;
    (void)a1;
    (void)id;
    return darwin::NOT_SUPPORTED;
  }

  // of the thread of the loader that handles a call; 0: not known
  virtual uint64_t threadId() const { return 0; }

  // Real threads: thread_suspend, thread_resume and the registers of a thread
  // (the order of threadState). They return the Mach kernel result.
  // suspendThread returns when the thread has stopped; the calling thread
  // itself stops when its call returns.
  virtual int suspendThread(uint64_t id) {
    (void)id;
    return darwin::MACH_FAILURE;
  }

  virtual int resumeThread(uint64_t id) {
    (void)id;
    return darwin::MACH_FAILURE;
  }

  virtual int accessThread(uint64_t id, std::vector<uint64_t> &state,
                           bool write) {
    (void)id;
    (void)state;
    (void)write;
    return darwin::MACH_FAILURE;
  }

  // Around a host call that can block: BEGIN releases the lock of the loader
  // state, the call with BEGIN false takes it again.
  virtual void hostWait(bool begin) { (void)begin; }

  // Before hostWait(true), for a call that may never return: a CPU that runs
  // the program in another process has to notice from now on when that process
  // ends.
  virtual void watchProgram() {}

  // fork(): HOSTFORK forks this process. A runner that has the program in
  // another process copies that one too. Returns what fork does, with errno. In
  // the child, only the calling thread exists.
  virtual pid_t forkProcess(const std::function<pid_t()> &hostFork) {
    return hostFork();
  }

  // Adds the CPU time (microseconds) of the helpers that ran the program and
  // that the kernel does not count for the parent of this process: those that
  // have ended without being reaped, and the one that still runs.
  virtual void takeHelperTimes(uint64_t &, uint64_t &) {}

  // The diagnosis of MACHO_RUN_INSN_COUNTS=1, at the end of the program.
  virtual void printCounters() {}

  // vfork(): the child uses the memory of this process, and the call returns
  // here when the child has started another program or has ended. False from
  // canVfork: the runner can only copy.
  virtual bool canVfork() const { return false; }

  virtual pid_t vforkProcess(const std::function<pid_t()> &hostFork) {
    return forkProcess(hostFork);
  }

  // Whether this process is such a child. Its system calls that change the
  // mappings go through parentCall.
  virtual bool isVforkChild() const { return false; }

  // The parent runs the current system call; the registers then hold the
  // result. FD: see CpuHandler::callOfChild.
  virtual void parentCall(int fd) { (void)fd; }

  // Held by HOSTFORK around the fork, after the locks of the timer thread: a
  // lock of the runner that no thread may hold at that moment.
  virtual void forkLock(bool on) { (void)on; }

  // Sends a signal of the host to the process of hostPid(), if there is one.
  virtual void signalHelper(int sig) { (void)sig; }

  // The program called setpgid for itself, or setsid (PGID 0): the process of
  // hostPid() follows.
  virtual void setGroup(int pgid) { (void)pgid; }

  // end the helper, before an exec or when the loader gives up
  virtual void shutdown() {}

  // Before an execve of the host with real threads. False: this has ended the
  // helper, and the program cannot go on if the call fails.
  virtual bool prepareExec() {
    shutdown();
    return false;
  }

  // In the child of a fork, before the timer thread of the loader starts again
  // and signals arrive: only the current thread is left.
  virtual void forkedChild() {}

  // Threads: save and restore the CPU state of a thread.
  virtual Context contextSave() {
    throw Fail(EXIT_INTERNAL, "contextSave is not supported");
  }

  virtual void contextRestore(Context) {
    throw Fail(EXIT_INTERNAL, "contextRestore is not supported");
  }

  virtual void contextFree(Context) {}

  // The debugger (--gdb, core/gdbstub.cpp). A run stops before the instruction
  // at a breakpoint executes; ADDR has no Thumb bit. False when the runner has
  // no breakpoints.
  virtual bool setBreakpoint(uint64_t addr, bool on) {
    (void)addr;
    (void)on;
    return false;
  }

  // The next run does not stop at the breakpoint at ADDR if that is its first
  // instruction (the thread resumes there after the debugger stopped it).
  virtual void skipBreakpointOnce(uint64_t addr) { (void)addr; }

  // Watchpoints: a run stops after an access (TYPE 1 write, 2 read, 3 both) to
  // ADDR..ADDR+LEN. False when the runner has none.
  virtual bool setWatchpoint(uint64_t addr, uint64_t len, int type, bool on) {
    (void)addr;
    (void)len;
    (void)type;
    (void)on;
    return false;
  }

  // The watchpoint access that ended the last run: its address and type (1
  // write, 2 read), false: none.
  virtual bool watchpointHit(uint64_t &addr, int &type) {
    (void)addr;
    (void)type;
    return false;
  }

  // The breakpoint that ended the last run, or ~0: none.
  virtual uint64_t breakpointHit() { return ~0ull; }

  // The register NAME of the debugger's target description (x0, cpsr, rip, st0,
  // xmm3, d7 ...) of the current thread: N bytes, little endian. False when the
  // runner does not know it.
  virtual bool debugReg(const std::string &name, void *buf, size_t n,
                        bool write) {
    (void)name;
    (void)buf;
    (void)n;
    (void)write;
    return false;
  }
};

// Creates the Unicorn runner (unicorn/unicorn.cpp). Fails with EXIT_BAD_IMAGE
// when ARCH is not implemented yet.
std::unique_ptr<Cpu> makeUnicornCpu(ArchKind arch, const CpuOptions &o,
                                    CpuHandler *h);

// Creates the experimental runner with dynarmic (dynarmic/dynarmic.cpp) for
// arm64 programs. Only with HAVE_DYNARMIC. CACHEDIR is for the translations of
// real threads ("": they are not kept), with at most CACHESIZE megabytes.
std::unique_ptr<Cpu> makeDynarmicCpu(CpuHandler *h, bool ilp32,
                                     bool realThreads,
                                     const std::string &cacheDir,
                                     uint64_t cacheSize);

// The commit of dynarmic that was built in.
std::string dynarmicCommit();

// Whether the host lets this process reserve the address space that the
// dynarmic runner needs (ulimit -v may not).
bool dynarmicCanReserve();

// The end of the address space of a program in the dynarmic runner.
const uint64_t DynarmicMemoryEnd = 1ull << 46;

// Creates the native runner (native/native.cpp): the program runs on the host
// CPU in a helper process. ARGV is the program and its arguments: the helper
// shows them in ps and takes the name of the program for its process name. The
// program is in the message when the host does not fit the architecture.
std::unique_ptr<Cpu> makeNativeCpu(ArchKind arch,
                                   const std::vector<std::string> &argv,
                                   CpuHandler *h, bool realThreads);

// The lowest address that the native runner can map: vm.mmap_min_addr of the
// host (0 on macOS).
uint64_t hostLowestAddress();

#endif // OSXCROSS_MACHO_RUN_CPU_CPU_H
