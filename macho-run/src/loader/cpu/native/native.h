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

#ifndef OSXCROSS_MACHO_RUN_CPU_NATIVE_NATIVE_H
#define OSXCROSS_MACHO_RUN_CPU_NATIVE_NATIVE_H

#include "../../../native-runner/direct-call.h"
#include "cpu/cpu.h"
#include "support/cpu-affinity.h"
#include <atomic>
#include <condition_variable>
#include <exception>
#include <functional>
#include <map>
#include <mutex>
#include <sys/resource.h>

namespace native {
int waitReadable(int fd, int ms); // as poll; MS < 0: no time limit
bool waitProcess(int pidfd);      // until it has ended; false: it cannot wait
double nowS();                    // seconds of the steady clock
const char *sigName(int sig);     // for a message

// The address range of the helper (native-runner/build.sh).
struct Area {
  uint64_t lo, hi;
};

struct Slots { // slots of the register block per role
  int nregs;   // words in the block
  int wsize;   // bytes per word
  int pc, lr, sp, fp, num, a[6], ret;
};

// Each operation occupies four words in the message read by
// native-runner/helper.c.
// MAP_SHARED_PAGES and MAP_PRIVATE_PAGES also consume one descriptor in the
// ancillary data. CTX_SAVE and CTX_RESTORE (address = slot) and SET_SLICE
// (address = microseconds) take no descriptor. With real threads: SPAWN
// (address = pc, size = sp) takes the descriptor of the new thread's channel,
// SPAWN_ARGS follows it (address and size = the two arguments, prot = the
// number of its record in the shared table), REAL_THREADS (address = size of a
// guest word, with the descriptor of the shared table) switches the helper to
// this mode. ADDR32 (arm64_32): the program takes 32-bit addresses, and the
// helper continues a branch to an address above 4 GB at its lower half.
enum MappingOp : uint64_t {
  MAP_SHARED_PAGES = 0,
  PROTECT = 1,
  UNMAP = 2,
  MAP_PRIVATE_PAGES = 3,
  CTX_SAVE = 4,
  CTX_RESTORE = 5,
  SET_SLICE = 6,
  SPAWN = 7,
  SPAWN_ARGS = 8,
  REAL_THREADS = 9,
  SET_NAME = 10, // address, size, prot hold the 24 bytes of the name
  ADDR32 = 11,
  // address, size, prot | the segment id in the bits above: shmat
  MAP_SHM = 12,
  FORK_LIFE = 13, // the descriptor of the lifeline for the next FORK
  // the descriptor of the channel for the child; the helper answers with
  // TRAP_FORKED
  FORK = 14,
  SET_GROUP = 15, // address: the process group, 0 for a new session
  // arm64e: switch the keys of the thread off (new threads inherit that); ends
  // the helper if it cannot
  PTRAUTH_OFF = 16,
  // address, size: text in which the helper may replace instructions; prot: the
  // area for its stubs, with the size of the area in units of 64 KB in the low
  // 12 bits
  PATCH_TEXT = 17,
  INSN_COUNTS = 18, // the descriptor of the memory for InsnCounters
  // address, size: pages of the shared file mapping that has the page before
  // them (see showFileAgain)
  FILE_AGAIN = 19,
  // the helper answers with TRAP_APPLIED: all operations up to this one are
  // applied
  CONFIRM = 20
};

// The kind of a message of the helper after the register block.
// TRAP_FAULT: a fault of the program; the message then also holds the Linux
// signal, its si_code and si_addr. TRAP_STOP: the thread has finished a futex
// wait of its own and must not go on (Shared::stop). TRAP_FORKED: the answer to
// Fork, with the pid of the child or a negative errno in the place of the
// signal.
enum TrapKind : uint64_t {
  TRAP_SYSCALL = 0,
  TRAP_SLICE_END = 1,
  TRAP_THREAD_EXIT = 2,
  TRAP_FAULT = 3,
  TRAP_STOP = 4,
  TRAP_FORKED = 5,
  TRAP_APPLIED = 6 // the answer to CONFIRM
};

// The record of a thread in the memory shared with the helper (struct shared in
// native-runner/helper.c); the register block of the thread follows it.
struct Shared {
  uint32_t stop; // the thread has to ask the loader after a futex wait
  // the thread is in a futex wait, and the block holds its registers
  uint32_t waiting;
  uint32_t tid; // the thread in the host, 0 until it runs
  // the thread leaves SIGALRM alone inside the C library while this is the
  // number of the last signal
  uint32_t held;
  // the signal mask of the program, which setjmp and longjmp read
  uint32_t mask;
  uint32_t unused;
};

// Parts of the record for a call without SIGSYS and the socket, see
// native-runner/direct-call.h.
struct DirectAsk {
  uint32_t listening, unused;
  uint64_t regs[18];
};

struct DirectAnswer {
  uint32_t answer, unused;
  uint64_t result;
  uint32_t answered, moved;
};

// struct patch_counters in native-runner/patch-aarch64.h.
struct InsnCounters {
  uint64_t emulated[64], patched[64]; // by enum a64_kind
  uint64_t retried, rewound, finished, faulted, noStub;
};

enum {
  SHARED_COUNT = 8192,
  SHARED_SIZE = 512
}; // NSHARED and SHARED_SIZE of the helper

// The native runner: the CPU of a program that runs on the host CPU in the
// helper process. With real threads every thread of the program has a thread of
// the helper, a channel to it (a socket) and a thread of the loader that serves
// the channel. With green threads one thread does all of it and takes no lock.
//
// Locks of the real threads:
//
// - lock, the lock of the loader: the state of this class and of the loader
//   behind CpuHandler. A thread of the loader holds it while it handles a call
//   and releases it while it waits for the helper, in a host call that can
//   block (hostWait) and while it waits on a condition variable, all of which
//   belong to this lock (Channel::stateCv, threadEndCv, helperGoneCv). Without
//   it, the serving thread receives into its own Channel (recvBlock), and
//   answer() sends an answer that has no operations.
// - kickLock: records and the writes of pid, pidFd and lifelineFd, for the
//   threads that do not take the lock: kick and kickThread come from the timer
//   thread. becomeChild writes records without it.
//
// The order is lock, then kickLock; nothing takes lock while it holds kickLock.
// A fork of the loader holds, in this order, lock, the locks of the timer
// thread and of kqueue, and kickLock (Signals::fork, forkLock). setHelper takes
// the mutex of the terminal code under kickLock. The mutex of LoaderFdLimit is
// held only while one is made or destroyed.
//
// The words in the memory that the helper shares (Shared, DirectAsk,
// DirectAnswer) are accessed atomically, without a lock.
//
// No signal handler of the loader uses this class. The child of the fork in
// launch() only runs execHelper. The child of copyProcess has one thread, which
// holds the lock; it makes the state its own in enterChild before it returns to
// the caller.
class NativeCpu : public Cpu {
public:
  NativeCpu(ArchKind arch, const std::vector<std::string> &argv, CpuHandler *h,
            bool real);

  ~NativeCpu() override;

  // ---- Memory ----
  bool map(uint64_t addr, uint64_t size, int prot) override;

  bool isShared(uint64_t addr) const override;
  bool mapShared(uint64_t addr, uint64_t size, int prot) override;

  bool protect(uint64_t addr, uint64_t size, int prot) override;

  bool unmap(uint64_t addr, uint64_t size) override;

  // A segment from a file: the helper maps the pages of the file privately, and
  // so does this process (the host block); a page that is written becomes a
  // memfd page in both (promote). The rest of the range is a memfd.
  bool mapFile(uint64_t addr, uint64_t size, int prot, const Bytes &d,
               uint64_t off, uint64_t filesize, bool guestWrites) override;

  bool mapCopy(uint64_t addr, uint64_t size, int prot, const uint8_t *init,
               size_t n) override {
    return mapInit(addr, size, prot, init, n, false, false);
  }

  bool mapShm(uint64_t addr, uint64_t size, int prot, int shmid,
              uint64_t shmbytes, bool readOnly) override;

  bool mapHostFile(uint64_t addr, uint64_t size, int prot, int fd, uint64_t off,
                   bool writable) override;

  // The helper maps the file without write access. At the first write the
  // loader copies some pages to the memfd.
  bool mapPrivateFile(uint64_t addr, uint64_t size, int prot, int fd,
                      uint64_t off) override;

  void keepContents(uint64_t addr, uint64_t size) override {
    promoteLazy(addr, size);
  }

  bool covered(uint64_t addr, uint64_t size) const override;
  bool writable(uint64_t addr, uint64_t size) const override;

  uint8_t *hostPtr(uint64_t addr, size_t n, bool write) override;
  bool mapInit(uint64_t addr, uint64_t size, int prot, const uint8_t *init,
               uint64_t initlen, bool shared = false, bool populate = true);
  bool discard(uint64_t addr, uint64_t size) override;

  uint64_t lowestAddress() const override;

  uint64_t highestAddress() const override;

  bool read(uint64_t addr, void *buf, size_t n) override;

  bool write(uint64_t addr, const void *buf, size_t n) override;
  bool store(uint64_t addr, const void *buf, size_t n) override;
  // the range is covered
  bool writeMapped(uint64_t addr, const void *buf, size_t n);

  bool region(uint64_t addr, uint64_t *start, uint64_t *end,
              int *prot) override;
  bool vacate(uint64_t start, uint64_t end) override;

  uint64_t stubSize(uint64_t textSize) const override;
  void patchText(uint64_t addr, uint64_t size, uint64_t stubs,
                 uint64_t stubSize) override;
  void printCounters() override;

protected:
  bool fileHasPage(uint64_t addr) override;
  bool putZeros(uint64_t addr, uint64_t size) override;
  bool showFile(uint64_t addr, uint64_t size) override;

public:
  // ---- Cpu ----
  uint64_t regVal(int slot) const;

  uint64_t reg(Reg r) override;

  void setReg(Reg r, uint64_t v) override;

  void disablePtrauth() override {
    ops.push_back({PTRAUTH_OFF, 0, 0, 0, -1, false, nullptr, false});
  }

  // the host CPU starts the program with FP and SIMD enabled
  void initState() override {}

  void stop() override;

  // from the timer thread, without the lock
  void kick() override;

  // from the timer thread, without the lock
  void kickThread(uint64_t id) override;

  std::vector<uint64_t> threadState() override;

  void setThreadState(const std::vector<uint64_t> &v) override;

  bool realThreads() const override { return real; }

  bool threadsRun() const override { return real && liveThreads > 1; }

  int hostPid() const override { return pid > 0 ? (int)pid : 0; }

  void library(uint64_t start, uint64_t size) override {
    libStart = start;
    libSize = size;
  }

  // from the timer thread: atomic words, no lock
  void newSignal() override;
  uint32_t signalNumber() const override;
  void holdSignal(uint64_t id, uint32_t number) override;

  [[noreturn]] void runThreads(uint64_t start, uint64_t timeoutUs) override;

  int spawnThread(uint64_t pc, uint64_t sp, uint64_t a0, uint64_t a1,
                  uint64_t id) override;

  uint64_t threadId() const override;

  int suspendThread(uint64_t id) override;

  int resumeThread(uint64_t id) override;

  int accessThread(uint64_t id, std::vector<uint64_t> &state,
                   bool write) override;

  void hostWait(bool begin) override;
  void watchProgram() override;

  void shutdown() override;

  pid_t forkProcess(const std::function<pid_t()> &hostFork) override {
    return copyProcess(hostFork, nullptr);
  }

  // vfork.cpp
  bool canVfork() const override;
  pid_t vforkProcess(const std::function<pid_t()> &hostFork) override;
  void takeHelperTimes(uint64_t &user, uint64_t &system) override;

  bool isVforkChild() const override { return parent.count != nullptr; }

  void parentCall(int fd) override;

  void forkLock(bool on) override {
    if (on)
      kickLock.lock();
    else
      kickLock.unlock();
  }

  void signalHelper(int sig) override;

  void setGroup(int pgid) override {
    ops.push_back({SET_GROUP, (uint64_t)pgid, 0, 0, -1, false, nullptr});
  }

  // COUNT is the time slice in microseconds for the threads (0: no preemption);
  // run() returns when it ends, like Unicorn when it has executed COUNT
  // instructions.
  bool run(uint64_t start, uint64_t, uint64_t timeoutUs, uint64_t count,
           Fault &) override;

  // A thread's context: the register block (here) and the rest of the
  // registers, the flags and the FP and SIMD registers, which the helper keeps
  // in a slot.
  Context contextSave() override;

  void contextRestore(Context c) override;

  void contextFree(Context c) override;

private:
  // ---- Types ----

  // A memfd with memory of the program.
  struct Backing {
    int fd = -1;
    uint64_t size = 0, used = 0;

    Backing() = default;
    Backing(const Backing &) = delete;
    ~Backing();
  };

  // While one exists, the limit for the size of files (ulimit -f), which the
  // loader has from the program, does not apply to the memfds.
  struct FileSizeLimit {
    rlimit old = {RLIM_INFINITY, RLIM_INFINITY};
    bool changed = false;

    FileSizeLimit();
    ~FileSizeLimit();
  };

  // The mapping of [start, end) of the program.
  struct Region {
    uint64_t start = 0, end = 0;
    int prot = 0;
    // a shared mapping of a file (mapHostFile): never MADV_REMOVE, it would cut
    // the file
    bool file = false;
    // a file that is not open for writing: LOCAL cannot be written
    bool readOnly = false;
    // LOCAL is the file (mapPrivateFile), and the range at OFF of MEM is not
    // used yet
    bool lazy = false;
    // MAP_SHARED | MAP_ANON: other processes may have it after a fork (MEM is
    // its own)
    bool shared = false;
    // address of the first page in this process, null while reserved
    uint8_t *local = nullptr;
    // the memfd, null for a file, a segment of shmat or while reserved
    std::shared_ptr<Backing> mem;
    uint64_t off = 0; // the offset of the start in MEM
  };

  static const uint64_t ArenaSize = 1ull << 40;

  // Where allocate() takes the memory of new mappings from, in turns. The
  // kernel locks a memfd for every page that is written the first time, so
  // threads that write to mappings of one memfd wait for each other.
  static const unsigned MaxArenas = 16;

  // A mapping without access from this size on is reserved: only the helper has
  // it, until something needs its memory (commit). ThreadSanitizer blocks 75 TB
  // in this way, for which this process has no room beside 41 TB of shadow
  // memory.
  static const uint64_t ReserveSize = 1ull << 40;

  // An operation of the next message to the helper (MappingOp).
  struct Op {
    MappingOp kind;
    uint64_t addr, size, prot;
    int fd;
    bool owned;                   // the descriptor is ours to close
    std::shared_ptr<Backing> mem; // keeps the descriptor open otherwise
    bool shared;                  // Region::shared
  };

  // The channel of a thread of the program: the socket to its thread of the
  // helper and its registers.
  struct Channel {
    int sock = -1;
    std::vector<uint64_t> regs;
    uint64_t id = 1; // the number of the guest thread
    // the call that the loader works on came without the socket
    bool direct = false;
    std::vector<uint64_t> asked; // its registers
    bool started = false;        // the helper thread has sent a message
    // TRAP_FAULT: Linux signal, si_code, si_addr, access (as Fault::access)
    uint64_t fault[4] = {};
    // pc and address of the last fault that fixFault has handled, and how often
    // in a row
    uint64_t fixed[2] = {};
    int fixes = 0;

    // thread_suspend. All of it belongs to the lock of the loader.

    // calls of thread_suspend without a thread_resume
    int suspended = 0;
    // accessThread calls that hold the thread for a moment
    int inspected = 0;
    // the loader has answered the thread: it runs, or waits in the helper
    bool running = false;
    int stopWaiters = 0; // threads in waitStopped for this one
    bool done = false;   // the thread has ended
    // and so has the thread of the loader that served it
    bool served = false;
    // registers of thread_set_state that the thread takes when it goes on
    std::vector<uint64_t> newState;
    int record = 0;                  // its number in the shared table
    std::condition_variable stateCv; // the thread stopped, ended or may go on

    bool held() const { return suspended || inspected; }
  };

  // A memfd that takes a part of the memory for the child, and the ranges to
  // copy: source, its offset, offset here, size.
  struct ForkMemory {
    struct Range {
      int fd;
      uint64_t from, to, size;
    };

    // [START, END) of the program is at OFF of TARGET.
    struct Part {
      uint64_t start, end, off;
      size_t target;
    };

    struct Target {
      std::shared_ptr<Backing> mem;
      std::vector<Range> ranges;
      uint64_t used = 0;
      int error = 0;
    };

    std::vector<Part> parts;
    std::vector<Target> targets;
  };

  // The descriptors of a fork and the new helper (fork.cpp).
  struct ForkEnds;

  // A child of vfork that has not started a program yet, in the parent.
  struct Vfork {
    int sock = -1, childSock = -1;
    // shared with the child: the number of changes of the mappings since the
    // vfork
    uint32_t *count = nullptr;
    std::vector<Op> changes; // those that the child does not have yet
  };

  // A call of the child of vfork to the parent, and the answers (vfork.cpp).
  struct Request;

  struct Reply;

  // A Cpu::Context.
  struct SavedContext {
    std::vector<uint64_t> regs;
    int slot;
  };

  enum RecvResult { RECEIVED, TIMED_OUT, HELPER_ENDED };

  // ---- helper-process.cpp ----

  // Starts the helper and connects mainChannel to it.
  void launch();

  // In the child of the fork in launch(): uses only programArgv.
  [[noreturn]] void execHelper(const std::string &path, int sock);

  void pushName();

  // Ends the helper, if need be, and says how it ended.
  Fail helperFailure();

  // Throws helperFailure().
  [[noreturn]] void helperEnded();

  // WAIT=false: the loader is about to exit and does not need the status. The
  // helper then dies in parallel with the loader instead of before it, and a
  // mapping of a few hundred MB takes a few ms to tear down.
  void killHelper(bool wait = true);

  // ---- channel.cpp ----

  uint32_t *lastSignal() const {
    return reinterpret_cast<uint32_t *>(shared + SHARED_SIZE) - 1;
  }

  // The process id of the program, which getpid reads. Every process has a
  // table of its own, the child of vfork too.
  void setProgramPid() {
    reinterpret_cast<int32_t *>(shared + SHARED_SIZE)[-2] = getpid();
  }

  Shared *record(int number) const {
    return reinterpret_cast<Shared *>(shared + (size_t)number * SHARED_SIZE);
  }

  DirectAsk *directAsk(const Channel &c) const {
    return reinterpret_cast<DirectAsk *>(
        reinterpret_cast<uint8_t *>(record(c)) + DIRECT_LISTENING);
  }

  DirectAnswer *directAnswer(const Channel &c) const {
    return reinterpret_cast<DirectAnswer *>(
        reinterpret_cast<uint8_t *>(record(c)) + DIRECT_ANSWER);
  }

  Shared *record(const Channel &c) const { return record(c.record); }

  void takeLock(std::unique_lock<std::mutex> &l);

  // The pending mapping changes, then the registers: the helper continues the
  // program unless GO is false.
  void sendBlock(Channel &c, bool go = true);

  void answer(Channel &c, std::unique_lock<std::mutex> &l);

  // Sends the registers of C without operations; the lock is not held.
  void sendRegs(Channel &c);

  // A register block of a message, from and to the words of REGS.
  void loadBlock(std::vector<uint64_t> &regs, const uint8_t *p) const;

  void storeBlock(uint8_t *p, const std::vector<uint64_t> &regs) const;

  // KIND is how the program stopped. HELPER_ENDED: the helper ended (see
  // helperFailure). DIRECT: also take a call that comes without the socket.
  RecvResult recvBlock(Channel &c, double deadline, uint64_t &kind,
                       bool direct = false);

  void takeDirect(Channel &c);

  // Ends the exchange of a direct call without the socket if only its result is
  // new. LAST: no operations or messages follow. The lock need not be held.
  bool answerDirect(Channel &c, bool last);

  // ---- registers.cpp ----

  // The slot of R in the register block, -1: it has none.
  int slotOf(Reg r) const;

  // Converts between the slots of the register block and the thread state of
  // Darwin (Cpu::threadState).
  std::vector<uint64_t> stateOf(const std::vector<uint64_t> &regs) const;

  void changeState(std::vector<uint64_t> &regs,
                   const std::vector<uint64_t> &v) const;

  Fault faultOf(const Channel &c);

  // ---- threads.cpp ----

  // The channel of the thread ID of the program, null when it has ended.
  Channel *findThread(uint64_t id);

  void setStop(Channel &c);

  bool waitStopped(Channel &c);

  void dropEnded();

  void park(Channel &c, std::unique_lock<std::mutex> &l);

  // Takes the thread of C out of the threads of the program.
  void threadEnded(Channel &c);

  // Wakes the threads of the loader that wait, also for a child of vfork.
  void wakeAll();

  double limitOf(const Channel &c) const { return &c == primary ? limit : 0; }

  Channel &channel() { return currentChannel ? *currentChannel : mainChannel; }

  bool helperHasRoom() const;

  // Real threads: serve the channel of a thread until the thread or the program
  // ends. L holds the lock except while the loader waits for the helper.
  void serve(Channel &c, std::unique_lock<std::mutex> &l);

  void awaitEnd(std::unique_lock<std::mutex> &l);

  void endProgram(std::exception_ptr e);

  int threadsResult() const;

  void finish(Channel &c, std::unique_lock<std::mutex> &l);

  // ---- native.cpp ----

  void setRecord(uint64_t id, int number);

  // Sets pid and tells the terminal code; takes kickLock.
  void setHelper(pid_t p);

  void trapped();

  // ---- mappings.cpp ----

  unsigned arenaCount() const;

  static std::shared_ptr<Backing> newBacking(uint64_t size, uint64_t wanted);

  static uint64_t hugeGap(uint64_t addr, uint64_t size, uint64_t off);

  bool allocate(uint64_t addr, uint64_t size, std::shared_ptr<Backing> &mem,
                uint64_t &off);

  static bool reserves(uint64_t size, int prot, bool shared) {
    return size >= ReserveSize && !prot && !shared;
  }

  // A mapping that only the helper has (see ReserveSize).
  bool reserve(uint64_t addr, uint64_t size);

  bool commit(uint64_t addr, uint64_t size);

  bool vacant(uint64_t addr, uint64_t size) const;

  // The helper can have two more mappings. An estimate: it has about one for
  // each region, and some of its own.
  bool hasRoom() const {
    return regions.size() < 1000 || regions.size() + 500 < hostMappings();
  }

  // A region starts before ADDR and goes on behind it.
  bool splits(uint64_t addr) const {
    const Region *r = find(addr);
    return r && r->start < addr;
  }

  bool mapLocal(const Region &r);

  void pushMap(const Region &r);

  static void flush(uint8_t *p, size_t n) {
#if defined(__x86_64__)
    (void)p;
    (void)n; // the instruction cache of x86 is coherent
#else
    __builtin___clear_cache((char *)p, (char *)p + n);
#endif
  }

  // Makes AT the start of a region if it is inside one.
  void split(uint64_t at);

  std::map<uint64_t, Region>::iterator
  join(std::map<uint64_t, Region>::iterator it);

  // Unmaps R in this process and frees its pages of a memfd.
  void release(Region &r);

  // ---- file-pages.cpp ----

  bool mapBacked(uint64_t addr, uint64_t size, int prot, int fd, uint64_t off,
                 uint64_t filebytes, bool writable, bool shm);

  // Takes [A, E) out of fileback.
  void forgetFileback(uint64_t a, uint64_t e);

  // Make the file pages in ADDR..ADDR+N memfd pages (a copy of their contents),
  // in this process and in the helper.
  void promote(uint64_t addr, uint64_t n);

  // The same for the pages of mapPrivateFile. Those behind the end of the file
  // stay as they are.
  void promoteLazy(uint64_t addr, uint64_t n);

  // The program can go on after this fault: the loader has made the page
  // writable, or has covered the rest of the last page of a file.
  bool fixFault(Channel &c);

  // ---- memory-access.cpp ----

  // The region that holds ADDR, null if none does.
  Region *find(uint64_t addr);

  const Region *find(uint64_t addr) const;

  // region() without the areas of the stubs.
  bool hostRegion(uint64_t addr, uint64_t *start, uint64_t *end, int *prot);

  // ---- fork.cpp ----

  // signalHelper with kickLock held.
  void signalHelperLocked(int sig);

  int openForkEnds(ForkEnds &p);

  int forkHelper(Channel &ch, ForkEnds &p);

  // In the child of copyProcess.
  void enterChild(Channel &ch, const ForkEnds &p, Vfork *share,
                  ForkMemory &memory, const std::vector<uint64_t> &ranges);

  pid_t copyProcess(const std::function<pid_t()> &hostFork, Vfork *share);

  bool holdOthers(std::vector<Channel *> &held);

  // Lets the threads of holdOthers go on.
  void releaseOthers(std::vector<Channel *> &held);

  // In the child of copyProcess.
  void becomeChild(Channel &ch, int table);

  bool helperRuns() const;

  // Closes the lifeline and the pidfd; takes kickLock.
  void closeLife();

  void killForkedHelper(bool wait);

  // ---- fork-memory.cpp ----

  uint64_t copyTargets(uint64_t &total) const;

  void planCopies(ForkMemory &f, uint64_t share) const;

  int allocateTargets(ForkMemory &f);

  int writeCopies(ForkMemory &f);

  int copyMemory(ForkMemory &f);

  // In the child of copyProcess.
  void takeCopies(ForkMemory &f);

  // ---- vfork.cpp ----

  void noteChanges(const std::vector<Op> &done);

  void wakeVforks();

  void serveVfork(Channel &ch, Vfork &v);

  bool answer(Channel &ch, Vfork &v, const Request &q, int fd);

  // In the child of vfork: takes its end of the socket to the parent.
  void joinParent(Vfork &v);

  // In the child of a fork that a child of vfork has made.
  void leaveParent();

  bool askParent(Request &q, int fd, Reply &r, int *state);

  // CpuHandler::saveRanges of the parent of a vfork. False: the parent has
  // ended.
  bool parentRanges(std::vector<uint64_t> &words);

  bool syncMemory();

  bool promoteInParent(uint64_t addr, uint64_t n);

  // In the child of vfork: repeats one change of the mappings of the parent.
  void takeChange(Op o);

  void dropLocal(uint64_t a, uint64_t e);

  bool applyOps(Channel &ch, const Vfork &v);

  // ---- patch.cpp ----

  // The slots of the register block of arm64.
  static const Slots *a64Slots();

  // Sets patches (MACHO_RUN_PATCH).
  void startPatches();

  // Takes the areas of stubs in [A, E) out of stubAreas.
  void forgetStubs(uint64_t a, uint64_t e);

  // The memory of InsnCounters if MACHO_RUN_INSN_COUNTS=1.
  void startCounters();

  // ---- State ----

#ifdef __linux__
  // not with real threads: they must run on several CPUs
  std::unique_ptr<RunnerAffinity> affinity;
#endif

  std::vector<std::shared_ptr<Backing>> arenas;

  unsigned nextArena = 0;

  CpuHandler *handler;

  bool x86; // x86_64

  bool i386;

  const Slots *slots;

  const char *helper;

  Area area;

  uint64_t wordMask;

  // bytes of a pointer of the program: 4 for arm64_32, although its registers
  // have 8
  int programWordSize;

  // The threads that have not ended, by the number of the guest thread.
  std::map<uint64_t, Channel *> channels;

  uint8_t *shared = nullptr; // SHARED_COUNT records of SHARED_SIZE bytes

  std::vector<int> freeRecords;

  // records that were given out at least once; 0 is that of the first thread
  int usedRecords = 1;

  std::mutex kickLock; // see the locks above

  // the records of the threads by their numbers
  std::map<uint64_t, int> records;

  uint64_t libStart = 0, libSize = 0;

  // the thread of this process that watches the time limit and the end of the
  // last thread
  Channel *primary = &mainChannel;

  double limit = 0; // the time limit, 0: none

  std::vector<Vfork *> vforks;

  struct {         // in the child
    int sock = -1; // -1 also when the parent has ended
    uint32_t *count = nullptr;
    uint32_t seen = 0;
  } parent;

  // the first thread; with the green threads the only channel
  Channel mainChannel;

  std::vector<std::unique_ptr<Channel>> threadChannels;

  // the channel that this thread of the loader serves
  // __thread: other files read them without a call (TLS wrapper)
  static __thread Channel *currentChannel;

  // its hold of the lock
  static __thread std::unique_lock<std::mutex> *currentLock;

  bool real;

  std::vector<std::string> programArgv; // the program and its arguments

  std::mutex lock; // see the locks above

  std::condition_variable threadEndCv; // the program ended, or a thread ended

  // threads of the program that have not ended
  int liveThreads = 1;

  // threads in a host call that can block (hostWait)
  int threadsInHostCalls = 0;

  bool watched = false; // watchProgram() has run for this helper

  int watchFd = -1; // its pidfd, open until the process ends

  // the helper has ended; the thread of watchProgram() waits for a thread in a
  // host call before it ends the program
  bool helperGone = false;

  std::condition_variable helperGoneCv; // for that

  // the thread that sets it keeps the lock and ends the process (finish)
  bool ended = false;

  bool exited = false; // by exit or abort

  bool timedOut = false;

  std::exception_ptr error; // what ended the program

  uint64_t lastOpNumber = 0; // numbers of the messages with operations

  std::map<uint64_t, Region> regions;

  std::vector<Op> ops;

  // ranges that are still the file (start, end; whole pages)
  std::map<uint64_t, uint64_t> fileback;

  // MACHO_RUN_PATCH: the areas of patchText (start, end), and the counters of
  // MACHO_RUN_INSN_COUNTS (patch.cpp).
  bool patches = false;

  std::map<uint64_t, uint64_t> stubAreas;

  InsnCounters *counters = nullptr;

  pid_t pid = -1;

  // of helpers that ended without being reaped (takeHelperTimes)
  uint64_t lostUserUs = 0, lostSystemUs = 0;

  // of a helper that a fork made: the write end of its lifeline
  int lifelineFd = -1;

  int pidFd = -1; // and its pidfd

  bool stopped = false;

  std::atomic<bool> started{false};

  uint64_t sliceUs = 0;

  // contexts of the helper; slot 0 holds the start state of the program
  std::vector<bool> slotUsed;

  int status = 0;
};
} // namespace native

#endif // OSXCROSS_MACHO_RUN_CPU_NATIVE_NATIVE_H
