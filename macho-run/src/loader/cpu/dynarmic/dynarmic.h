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

#ifndef OSXCROSS_MACHO_RUN_CPU_DYNARMIC_DYNARMIC_H
#define OSXCROSS_MACHO_RUN_CPU_DYNARMIC_DYNARMIC_H

// The experimental dynarmic backend: arm64, arm64e and arm64_32 programs on
// x86_64 Linux. See docs/development/loader/dynarmic.md.

#include <atomic>
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <pthread.h>
#include <sys/mman.h>
#include <vector>
#include <dynarmic/interface/A64/a64.h>
#include <dynarmic/interface/exclusive_monitor.h>
#include "cpu/cpu.h"
#include "cache.h"
#include "ptrauth.h"

namespace dynarmic {

namespace A64 = Dynarmic::A64;
using Dynarmic::HaltReason;

// The addresses 0 to 2^46 of the program are one reservation of the host
// without access. An access of translated code is one host instruction on base
// + address. Where the host page does not allow it, dynarmic catches the
// SIGSEGV and calls the memory callback, which finds out whether the program
// may do the access. It also calls it for addresses above 2^46, so only atomics
// (see DynarmicCpu::start) can reach the memory of the loader.
const int ArenaBits = 46;
const uint64_t ArenaSize = 1ull << ArenaBits, PageSize = 4096;
static_assert(ArenaSize == DynarmicMemoryEnd,
              "the reservation and DynarmicMemoryEnd differ");

inline void *reserveArena() {
  return mmap(nullptr, ArenaSize, PROT_NONE,
              MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
}

// Real threads: the space for translations, and how much of it is left when
// they are dropped and made again.
const size_t CodeSize = 256 << 20, CodeReserve = 8 << 20;
const HaltReason CodeFull = HaltReason::UserDefined8; // it is nearly full

enum Access { READ = 1, WRITE = 2, FETCH = 3 }; // Fault::access

const HaltReason Interruption = HaltReason::UserDefined2;

// The signal of the host that ends a wait in mrun_fwait_sig, and its mask in
// this thread.
int wakeSignal();
void blockWakeSignal(bool on);

// The Cpu of a program that dynarmic runs. makeDynarmicCpu() makes it for the
// Machine. The reservation at base stays until the process ends.
//
// With real threads every thread of the program is a thread of the loader with
// a Jit of its own, and all of them share the translations. Each one runs
// translated code and handles the system calls of its thread itself. Besides
// them there are the timer thread of Signals and, with a time limit, a thread
// that ends the program (startLimit). With green threads there is one Jit,
// which the scheduler uses for all threads, one after the other, on one thread
// of the loader.
//
// Locks of the real threads:
//
// - lock, the lock of the loader: the state of this class and of the loader
//   behind CpuHandler, including the fields of Thread from suspended on. A
//   thread holds it while it handles a call. It releases it while it runs code
//   of the program, also in localCall(), in a host call that can block
//   (hostWait) and while it waits on a condition variable (Thread::stateCv,
//   threadEndCv).
// - the lock of the regions (Reading, Changing): regions, which the callbacks
//   of translated code read without lock. Only a thread with lock changes them.
//   A thread with a Reading does not take lock, as the thread that has lock may
//   be waiting for the Reading.
// - kickLock: kickable and Thread::host, for the timer thread, which calls kick
//   and kickThread without lock.
// - TranslationCache::mu: the images and entries of the translation cache.
//   codeChanged also comes without lock, from ic ivau in translated code.
// - Memory::tailLock: the pages that coverTail has covered. The accesses of the
//   callbacks can take it, with a Reading (coverRange).
//
// The order is lock, then the lock of the regions, then Memory::tailLock. lock
// also comes before kickLock and TranslationCache::mu, under which no other
// lock is taken. A fork of the loader holds lock, the locks of the timer thread
// and of kqueue, and kickLock (Signals::fork, forkLock). The other threads of
// the program are stopped then (holdOthers), so none of them has a Reading,
// Memory::tailLock or TranslationCache::mu.
//
// The only signal handler of this class is that of wakeSignal(), installed in
// runThreads(): it sets Thread::wakeSent of the current thread.
//
// The child of a fork has one thread, which holds lock. forkedChild() takes the
// other threads out of kickable before the timer thread of the child starts
// (Signals::forkChild). becomeChild() makes the rest of the state that of the
// child after that, while the timer thread may already run.
class DynarmicCpu : public Cpu, private A64::UserCallbacks {
public:
  // ILP32: the program is arm64_32.
  DynarmicCpu(CpuHandler *h, bool ilp32, bool realThreads,
              const std::string &cacheDir, uint64_t cacheSize);

  // ---- memory.cpp ----
  bool map(uint64_t addr, uint64_t size, int prot) override;
  bool mapShared(uint64_t addr, uint64_t size, int prot) override;

  bool mapFile(uint64_t addr, uint64_t size, int prot, const Bytes &d,
               uint64_t off, uint64_t filesize, bool guestWrites) override;

  bool mapHostFile(uint64_t addr, uint64_t size, int prot, int fd, uint64_t off,
                   bool writable) override;

  bool mapPrivateFile(uint64_t addr, uint64_t size, int prot, int fd,
                      uint64_t off) override;

  void keepContents(uint64_t addr, uint64_t size) override;

  bool mapShm(uint64_t addr, uint64_t size, int prot, int shmid,
              uint64_t shmbytes, bool readOnly) override;

  bool isShared(uint64_t addr) const override;

  bool writable(uint64_t addr, uint64_t size) const override {
    return allowed(addr, size, MEM_W);
  }

  bool covered(uint64_t addr, uint64_t size) const override {
    return allowed(addr, size, 0);
  }

  bool protect(uint64_t addr, uint64_t size, int prot) override;
  bool unmap(uint64_t addr, uint64_t size) override;
  bool read(uint64_t addr, void *buf, size_t n) override;
  bool write(uint64_t addr, const void *buf, size_t n) override;
  uint8_t *hostPtr(uint64_t addr, size_t n, bool write) override;

  // Nothing has to be kept: when the program unmaps the memory meanwhile, the
  // call of the host fails with EFAULT, as that of the program would on macOS.
  uint8_t *pin(uint64_t addr, size_t n, bool write) override {
    return hostPtr(addr, n, write);
  }

  bool discard(uint64_t addr, uint64_t size) override;
  uint64_t highestAddress() const override { return ArenaSize; }

  bool region(uint64_t addr, uint64_t *start, uint64_t *end,
              int *prot) override;

  void codeChanged(uint64_t addr, uint64_t size) override;
  void imageLoaded(uint64_t addr, uint64_t size) override;

protected:
  bool fileHasPage(uint64_t addr) override;
  bool putZeros(uint64_t addr, uint64_t size) override;
  bool showFile(uint64_t addr, uint64_t size) override;

public:
  // ---- dynarmic.cpp ----
  bool enablePtrauth() override;
  bool checksPointers() const override { return pointersChecked; }

  uint64_t stripPointer(uint64_t p) const override {
    return pointersChecked ? p & ptrauth::Address : p;
  }

  void writeAuthPointers(const std::vector<AuthPointer> &pointers) override;

  // ---- registers.cpp ----
  uint64_t reg(Reg r) override;
  void setReg(Reg r, uint64_t v) override;
  void initState() override {}
  std::vector<uint64_t> threadState() override { return stateOf(self().jit()); }

  void setThreadState(const std::vector<uint64_t> &v) override {
    changeState(self().jit(), v);
  }

  Context contextSave() override;
  void contextRestore(Context c) override;
  void contextFree(Context c) override;

  // ---- run.cpp ----
  void stop() override;
  bool keepRunningIn(uint64_t lo, uint64_t hi) override;

  bool run(uint64_t start, uint64_t until, uint64_t timeoutUs, uint64_t count,
           Fault &f) override;

  void kick() override;

  // ---- threads.cpp ----
  void kickThread(uint64_t id) override;
  void newSignal() override;
  void holdSignal(uint64_t id, uint32_t number) override;
  void hostWait(bool begin) override;
  [[noreturn]] void runThreads(uint64_t start, uint64_t timeoutUs) override;

  int spawnThread(uint64_t pc, uint64_t sp, uint64_t a0, uint64_t a1,
                  uint64_t id) override;

  void shutdown() override;
  bool prepareExec() override;
  int suspendThread(uint64_t id) override;
  int resumeThread(uint64_t id) override;

  int accessThread(uint64_t id, std::vector<uint64_t> &state,
                   bool write) override;

  bool realThreads() const override { return real; }
  bool threadsRun() const override { return real && liveThreads > 1; }

  void library(uint64_t start, uint64_t size) override {
    libStart = start;
    libSize = size;
  }

  uint32_t signalNumber() const override { return lastSignal; }

  uint64_t threadId() const override {
    return real && currentThread ? currentThread->id : 0;
  }

  // ---- fork.cpp ----
  void forkLock(bool on) override;
  void forkedChild() override;
  pid_t forkProcess(const std::function<pid_t()> &hostFork) override;

private:
  // ---- types ----
  // Why the code of a thread of the program stopped.
  enum class Stop {
    NONE,
    CALL,
    UNDEFINED,
    BREAKPOINT,
    FAULTED,
    INTERRUPTED,
    HELD,
    CACHE_FULL,
    EXITED
  };

  // A thread of the program, and its host thread.
  struct Thread {
    explicit Thread(DynarmicCpu &cpu, uint64_t id) : cpu(cpu), id(id) {}

    DynarmicCpu &cpu;
    uint64_t id; // the number of the thread of the program
    uint64_t tpidr = 0, tpidrro = 0;

    // Made when it is first needed: enablePtrauth changes the configuration
    // before.
    A64::Jit &jit() {
      if (!theJit)
        cpu.makeJit(*this);

      return *theJit;
    }

    std::optional<A64::Jit> theJit;

    // Of the current run, by the callbacks:
    std::optional<Fault> fault;
    Stop trap = Stop::NONE;

    // Other threads read and write these without the lock of the loader.
    std::atomic<uint32_t> reading{0}; // it looks at the regions, see Reading
    // it is held or has registers to take, and asks the loader after a wait
    std::atomic<bool> stopped{false};
    // it waits in mrun_fwait, and its registers do not change
    std::atomic<bool> waiting{false};
    // it is not interrupted in the C library while this is the last signal
    std::atomic<uint32_t> heldSignal{0};
    // it waits in mrun_fwait_sig, which the wake signal of the host ends
    std::atomic<bool> bySignal{false};
    // a wake signal is on its way to the host thread
    std::atomic<bool> wakeSent{false};
    // valid under kickLock while the thread is in kickable
    pthread_t host{};

    uint64_t waitReturnPc = 0; // where the last call that waits returns
    uint64_t result = 0;       // of a call that go() did before Stop::Held
    bool hasResult = false;

    // The rest belongs to the lock of the loader.

    // calls of thread_suspend without a thread_resume
    int suspended = 0;
    int inspected = 0;    // calls that hold the thread for a moment
    bool running = false; // it does not handle a call
    int stopWaiters = 0;  // threads in waitStopped for this one
    bool done = false;    // the thread of the program has ended
    bool served = false;  // and so has the host thread
    // registers of thread_set_state that it takes when it goes on
    std::vector<uint64_t> newState;
    std::condition_variable stateCv; // the thread stopped, ended or may go on

    bool isHeld() const { return suspended || inspected; }
  };

  struct Region {
    uint64_t end = 0;
    int prot = 0;
    bool shared = false;    // with other processes
    bool readOnly = false;  // the host pages can never be written
    bool anonymous = false; // private memory without a file
    bool file = false;      // mapHostFile or mapPrivateFile
  };

  typedef std::map<uint64_t, Region> Regions;

  struct SavedContext {
    std::array<uint64_t, 31> x;
    std::array<A64::Vector, 32> v;
    uint64_t sp, pc, tpidr;
    uint32_t pstate, fpcr, fpsr;
  };

  // The lock of the regions. Only a thread that holds the lock of the loader
  // changes them (Changing), and only the callbacks of translated code read
  // them without that lock (Reading). A reader writes only to its own Thread,
  // so threads that read at the same time do not slow each other down.
  class Reading {
  public:
    explicit Reading(DynarmicCpu &cpu);
    ~Reading();
    Reading(const Reading &) = delete;

  private:
    std::atomic<uint32_t> *mine = nullptr; // null: nothing to do
  };

  class Changing {
  public:
    explicit Changing(DynarmicCpu &cpu);
    ~Changing();
    Changing(const Changing &) = delete;

  private:
    DynarmicCpu &cpu;
  };

  // ---- memory.cpp ----
  void split(uint64_t addr);
  void join(uint64_t addr);
  bool splits(uint64_t addr) const;
  bool hasRoom();
  // Maps [ADDR, ADDR + SIZE) in the reservation and adds R for it. False: the
  // range is not free or not in whole pages, or the host has no room.
  bool place(uint64_t addr, uint64_t size, int prot, int flags, Region r);
  void openMemory();
  // Reads or writes through /proc/self/mem, whatever the protection of the
  // page.
  bool forced(uint64_t addr, void *buf, size_t n, bool write) const;
  template <class F> bool copy(uint64_t addr, size_t n, bool write, F fn);

  // Never executable: the host runs only the translation. A page that the
  // program may only execute is not readable, as with Unicorn.
  static int hostProt(int prot) {
    return (prot & (MEM_R | MEM_W) ? PROT_READ : 0) |
           (prot & MEM_W ? PROT_WRITE : 0);
  }

  bool coveredPages(uint64_t addr, uint64_t size) const {
    return size && !(addr % PageSize) && !(size % PageSize) &&
           allowed(addr, size, 0);
  }

  // ---- access.h ----
  Regions::const_iterator find(uint64_t addr) const;

  bool allowed(uint64_t addr, uint64_t n, int prot,
               uint64_t *bad = nullptr) const;

  template <class T> bool access(uint64_t addr, T *v, bool write);
  // The accesses of the callbacks: they raise a fault where the program may not
  // make them.
  template <class T> T load(uint64_t tagged);
  template <class T> void store(uint64_t tagged, const T &v);

  // ---- dynarmic.cpp ----
  A64::UserConfig config();
  // Gives T its Jit.
  void makeJit(Thread &t);
  void startCache();
  void saveCode();

  // ---- registers.cpp ----
  // The registers in the order of the thread state of Darwin
  // (Cpu::threadState).
  static std::vector<uint64_t> stateOf(const A64::Jit &jit);
  static void changeState(A64::Jit &jit, const std::vector<uint64_t> &v);
  // The registers of an instruction: number 31 is SP or the zero register.
  uint64_t regOrSp(uint32_t number);
  uint64_t regOrZero(uint32_t number);
  void setRegOrZero(uint32_t number, uint64_t v);

  // ---- callbacks.cpp ----
  void raise(uint64_t bad, Access access);
  void firstOfPair(Fault &f);
  uint64_t lostByte(uint64_t addr, uint64_t n);
  std::optional<uint32_t> readCode(uint64_t addr);
  std::optional<uint32_t> MemoryReadCode(uint64_t addr) override;
  uint8_t MemoryRead8(uint64_t a) override;
  uint16_t MemoryRead16(uint64_t a) override;
  uint32_t MemoryRead32(uint64_t a) override;
  uint64_t MemoryRead64(uint64_t a) override;
  A64::Vector MemoryRead128(uint64_t a) override;
  void MemoryWrite8(uint64_t a, uint8_t v) override;
  void MemoryWrite16(uint64_t a, uint16_t v) override;
  void MemoryWrite32(uint64_t a, uint32_t v) override;
  void MemoryWrite64(uint64_t a, uint64_t v) override;
  void MemoryWrite128(uint64_t a, A64::Vector v) override;
  void interrupt(int number);
  void CallSVC(uint32_t) override;
  void ExceptionRaised(uint64_t pc, A64::Exception e) override;
  void InterpreterFallback(uint64_t pc, size_t) override;
  bool authenticate(uint64_t pc);

  void InstructionCacheOperationRaised(A64::InstructionCacheOperation op,
                                       uint64_t addr) override;

  void AddTicks(uint64_t n) override;
  uint64_t GetTicksRemaining() override;
  uint64_t GetCNTPCT() override;

  // ---- atomics.cpp ----
  template <class T> bool exchange(uint64_t tagged, T &expected, T desired);
  // Raises the fault of an exclusive or ordered access that is not aligned.
  void misaligned(uint64_t addr);

  template <class T, class V>
  bool storeExclusive(uint64_t addr, V value, V expected);

  bool isAtomicPair(uint64_t pc, uint32_t insn);
  bool atomicPair(uint64_t pc);
  bool MemoryWriteExclusive8(uint64_t a, uint8_t v, uint8_t expected) override;

  bool MemoryWriteExclusive16(uint64_t a, uint16_t v,
                              uint16_t expected) override;

  bool MemoryWriteExclusive32(uint64_t a, uint32_t v,
                              uint32_t expected) override;

  bool MemoryWriteExclusive64(uint64_t a, uint64_t v,
                              uint64_t expected) override;

  bool MemoryWriteExclusive128(uint64_t a, A64::Vector v,
                               A64::Vector expected) override;

  A64::AtomicCompareExchangeResult
  MemoryAtomicCompareExchange(uint64_t addr, size_t size, void *expected,
                              const void *desired) override;

  // ---- threads.cpp ----
  void addKickable(Thread &t);
  void removeKickable(Thread &t);
  void interruptThread(Thread &t);
  bool leaveAlone(Thread &t);
  void serve(Thread &t, std::unique_lock<std::mutex> &l);
  void resetCode();
  // The thread ID of the program, null when it has ended.
  Thread *findThread(uint64_t id);
  void endProgram(std::exception_ptr e);
  void wakeAll();
  void threadEnded(Thread &t);
  void dropEnded();
  void reportCounts() const;
  int threadsResult() const;
  void finish(Thread &t, std::unique_lock<std::mutex> &l);
  void startLimit();
  // Sets Thread::stopped from why the thread is held.
  static void setStopped(Thread &t);
  bool waitStopped(Thread &t);
  void park(Thread &t, std::unique_lock<std::mutex> &l);
  // The thread runs no code of the program now. CALLED: it has a call that has
  // ended; registers that were set while it waited take effect, except the
  // result register.
  void joinState(Thread &t, bool called);
  Thread &self() { return currentThread ? *currentThread : mainThread; }

  static uint64_t nowNs() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000 + (uint64_t)t.tv_nsec;
  }

  // ---- local-calls.cpp ----
  long futexWait(uint64_t addr, uint32_t value, uint64_t us);

  Stop waitCall(Thread &t, bool bySignal, uint64_t a0, uint64_t a1,
                uint64_t a2);

  Stop localCall(Thread &t);
  Stop go(Thread &t);

  // ---- fork.cpp ----
  bool holdOthers(std::vector<Thread *> &held);
  // Lets the threads of holdOthers go on.
  void releaseOthers(std::vector<Thread *> &held);
  void becomeChild(Thread &t);

  // ---- state ----
  CpuHandler *handler; // the loader

  // pointers of 4 bytes: the upper half of an address or argument register is
  // undefined
  const bool ilp32;
  const bool real;
  uint8_t *base; // of the reservation, which stays until the process ends
  Regions regions;

  // the result of the last find(), only with green threads
  mutable Regions::const_iterator lastFound = regions.end();

  // at most so many mappings of the host for the regions and the holes between
  // them
  size_t hostCount = 0;

  // hasRoom: the number of regions when the host had no room, 0: it has
  size_t fullSize = 0;
  std::atomic<bool> changing{false};
  int memFd = -1; // /proc/self/mem, see forced()
  Dynarmic::ExclusiveMonitor monitor{1};
  bool pointersChecked = false; // the signatures of pointers

  // the translations of real threads
  std::shared_ptr<A64::Jit::SharedCode> code;
  std::unique_ptr<TranslationCache> cache; // null: they are not kept

  // Green threads, of the current run:
  uint64_t instructionsLeft = 0; // instructions
  bool ending = false;
  uint64_t keepLo = 0, keepHi = 0; // keepRunningIn
  std::unique_ptr<Fail> pending;   // of the handler, rethrown by run()
  std::atomic<bool> kicked{false};

  // Real threads:
  // __thread: other files read them without a call (TLS wrapper)
  // the thread of the program of this host thread
  static __thread Thread *currentThread;
  static __thread std::unique_lock<std::mutex>
      *currentLock; // its hold of the lock

  // the first thread; with green threads the only one
  Thread mainThread{*this, 1};
  // The other threads, also ended ones that are still in use (dropEnded).
  std::vector<std::unique_ptr<Thread>> spawnedThreads;

  // those that have not ended, by their numbers
  std::map<uint64_t, Thread *> threads;
  std::mutex lock;                     // see the locks above
  std::condition_variable threadEndCv; // the program ended, or a thread ended

  // threads of the program that have not ended
  int liveThreads = 1;

  // the thread that sets it keeps the lock and ends the process (finish)
  bool ended = false;
  bool exited = false; // by exit or abort
  bool timedOut = false;
  std::exception_ptr error;      // what ended the program
  Thread *primary = &mainThread; // it waits for the end of the last thread
  double limit = 0;              // the time limit, 0: none
  uint64_t libStart = 0, libSize = 0;
  std::atomic<uint32_t> lastSignal{1};

  std::mutex kickLock; // see the locks above
  // how often resetCode has dropped all translations
  unsigned resets = 0;
  // the threads that the timer thread can interrupt: those in serve()
  std::map<uint64_t, Thread *> kickable;
};

} // namespace dynarmic

#include "access.h"

#endif // OSXCROSS_MACHO_RUN_CPU_DYNARMIC_DYNARMIC_H
