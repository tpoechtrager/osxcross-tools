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

#ifndef OSXCROSS_MACHO_RUN_CPU_UNICORN_UNICORN_H
#define OSXCROSS_MACHO_RUN_CPU_UNICORN_UNICORN_H

// The CPU backend that emulates with Unicorn.

#include "lse-minmax.h"
#include "ptrauth.h"
#include "unicorn-api.h"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <tuple>
#include <unistd.h>
#include <unicorn/unicorn.h>
#include <unicorn/arm.h>
#include <unicorn/x86.h>
#include "cpu/cpu.h"

extern const UcApi *ucf; // set by makeUnicornCpu before the first use

// The Cpu that emulates with Unicorn: the mappings of the program, its
// registers, its runs and what the debugger asks. Owned by Machine.
//
// The threads of a program take turns on it (Unicorn has only green threads),
// so one thread of the loader uses it at a time. Only kick() is meant for other
// threads, and the thread of a Timer calls uc_emu_stop. Only the Timer has a
// lock.
class UnicornCpu : public Cpu {
public:
  UnicornCpu(ArchKind a, const CpuOptions &o, CpuHandler *h);
  ~UnicornCpu();

  // The interface of Cpu and Memory, which document the methods.

  // --- unicorn.cpp ---

  bool enablePtrauth() override;
  bool checksPointers() const override;
  uint64_t stripPointer(uint64_t p) const override;

  // --- regions.cpp ---

  bool covered(uint64_t a, uint64_t n) const override;
  bool writable(uint64_t a, uint64_t n) const override;
  bool protect(uint64_t addr, uint64_t size, int prot) override;
  void codeAdded(uint64_t addr, uint64_t size) override;
  bool unmap(uint64_t addr, uint64_t size) override;
  bool region(uint64_t addr, uint64_t *start, uint64_t *end,
              int *prot) override;
  void filesCut() override;

  // --- memory.cpp ---

  bool map(uint64_t addr, uint64_t size, int prot) override;
  // The pages of a large mapping go back to the host instead of being
  // overwritten with zeros page by page.
  bool discard(uint64_t addr, uint64_t size) override;
  bool mapHostFile(uint64_t addr, uint64_t size, int prot, int fd, uint64_t off,
                   bool writable) override;
  bool mapPrivateFile(uint64_t addr, uint64_t size, int prot, int fd,
                      uint64_t off) override;
  bool isShared(uint64_t addr) const override;
  bool mapShared(uint64_t addr, uint64_t size, int prot) override;
  bool mapShm(uint64_t addr, uint64_t size, int prot, int shmid,
              uint64_t shmbytes, bool readOnly) override;
  bool mapFile(uint64_t addr, uint64_t size, int prot, const Bytes &d,
               uint64_t off, uint64_t filesize, bool guestWrites) override;
  // Not for writes to code: write() removes the translation.
  uint8_t *hostPtr(uint64_t addr, size_t n, bool write) override;
  bool read(uint64_t addr, void *buf, size_t n) override;
  bool write(uint64_t addr, const void *buf, size_t n) override;
  void keepContents(uint64_t addr, uint64_t size) override;
  void writeAuthPointers(const std::vector<AuthPointer> &pointers) override;

  // --- registers.cpp ---

  // Reg::PC of ARM32 carries the Thumb bit (bit 0) like the start address of
  // uc_emu_start.
  uint64_t reg(Reg r) override;
  void setReg(Reg r, uint64_t v) override;
  bool setThreadPointer(uint64_t base) override;
  void initState() override;
  std::vector<uint64_t> threadState() override;
  void setThreadState(const std::vector<uint64_t> &v) override;
  Context contextSave() override;
  void contextRestore(Context c) override;
  void contextFree(Context c) override;

  // --- run.cpp ---

  void stop() override;
  // Not uc_emu_stop: Unicorn also checks for a stop right after the memory
  // access of an instruction, and leaves the PC at that instruction. A stop
  // from another thread can arrive in between, and the next run then executes
  // the load or store again (ldr x8, [x23, x8] reads from a wrong address).
  // onBlock and onCount stop the run between two instructions.
  void kick() override;
  void allowKicks() override;
  bool takeRestart(uint64_t &pc) override;
  bool keepRunningIn(uint64_t lo, uint64_t hi) override;
  bool run(uint64_t start, uint64_t until, uint64_t timeoutUs, uint64_t count,
           Fault &f) override;

  // --- debug.cpp ---

  bool setBreakpoint(uint64_t addr, bool on) override;
  void skipBreakpointOnce(uint64_t addr) override;
  bool setWatchpoint(uint64_t addr, uint64_t len, int type, bool on) override;
  bool watchpointHit(uint64_t &addr, int &type) override;
  uint64_t breakpointHit() override;
  bool debugReg(const std::string &name, void *buf, size_t n,
                bool write) override;

protected:
  bool fileHasPage(uint64_t addr) override;
  bool putZeros(uint64_t addr, uint64_t size) override;
  bool showFile(uint64_t addr, uint64_t size) override;

private:
  // The loader keeps the mappings of the program itself, in memory of its own,
  // and Unicorn gets them as regions (uc_mem_map_ptr). QEMU can only have about
  // 1024 regions for ARM and 4096 for x86, and aborts with more. So the regions
  // are a cache of the mappings: a mapping becomes a region when it is made,
  // but when there are too many, old regions go, and onInvalid brings them back
  // when the program touches them.
  //
  // The program works with 4 KB pages, the host may have larger ones: P need
  // not be host page aligned, and several ranges can share a host page.
  struct Range {
    uint64_t end;
    int prot;
    uint8_t *p;    // the host memory of the start
    bool shared;   // with other processes
    bool readOnly; // the host pages cannot be written
    bool shm;      // a System V segment starts at P
    bool plain;    // anonymous and private
    uint32_t file; // the number of the mmap of a file, 0: none

    bool sameKind(const Range &o) const {
      return prot == o.prot && shared == o.shared && readOnly == o.readOnly &&
             plain == o.plain && !shm && !o.shm && file == o.file;
    }
  };
  typedef std::map<uint64_t, Range> Ranges;

  // A region of Unicorn: a part of one range.
  struct Piece {
    uint64_t end;
    // the number of the region, in the order in which they were made
    uint64_t age;
  };

  // Of a range of LazyMap bytes or more (the shadow memory of AddressSanitizer:
  // terabytes) Unicorn gets only pieces of at most LazyPiece bytes, when the
  // program touches them: uc_mem_unmap and a split of a region (mprotect or
  // munmap of a part, MAP_FIXED over a part) take time in proportion to the
  // size of the region, about 15 s per terabyte, and AddressSanitizer maps
  // parts of its reservations again and again.
  static const uint64_t LazyMap = 1ull << 32;
  static const uint64_t LazyPiece = 1ull << 26;

  // Less than QEMU allows: the time to make a region grows with the square of
  // their number, from 0.1 ms with 300 to 2 ms with 900.
  static const size_t MaxPieces = 600;

  static constexpr const char *BehindEnd =
      "access to a mapped file behind its end";

  // ARM32: Unicorn 2.1.4 reports the hints YIELD and WFE as invalid
  // instructions. They have already run then, and the pc is that of the next
  // instruction, so the run can go on. An invalid instruction right after a
  // hint looks the same and would come back here for ever. After HintResumes
  // times, also over several runs, run() finds out which of the two it is. A
  // longer instruction count is not checked: it ends the run, and --max-insns
  // has to stay exact.
  static constexpr uint64_t HintResumes = 1 << 20;

  // The time limit of a run: one thread for all runs that sleeps until the
  // deadline of the current one (Unicorn's own timer would start a thread for
  // every run, and runs of a few hundred instructions are common with threads).
  // The thread is detached, and a fork() of the program leaves it, with its
  // mutex, to the parent: the child leaks the Timer and starts another one. The
  // destructor tells the thread to end.
  struct Timer {
    std::mutex mu;
    std::condition_variable cv;
    std::chrono::steady_clock::time_point deadline;
    bool armed = false;
    bool quit = false; // the CPU is gone: the thread ends and frees the Timer
    pid_t pid = 0;
  };

  static uint64_t hostPage() {
    static const uint64_t Page = (uint64_t)sysconf(_SC_PAGESIZE);
    return Page;
  }

  // The protection of Unicorn for MEM_R, MEM_W and MEM_X.
  static uint32_t up(int p) {
    return (p & MEM_R ? UC_PROT_READ : 0) | (p & MEM_W ? UC_PROT_WRITE : 0) |
           (p & MEM_X ? UC_PROT_EXEC : 0);
  }

  // Sets the processor of --cpu; fails for one of another architecture.
  void setModel(const std::string &m);

  // --- regions.cpp ---

  // The range that holds A, ranges.end() if there is none.
  Ranges::iterator rangeAt(uint64_t a) {
    auto it = ranges.upper_bound(a);

    if (it == ranges.begin() || a >= (--it)->second.end)
      return ranges.end();

    return it;
  }

  Ranges::const_iterator rangeAt(uint64_t a) const {
    return const_cast<UnicornCpu *>(this)->rangeAt(a);
  }

  // A range that contains X starts at X from now on. A region that contains it
  // goes: the program often uses only a few parts, and Unicorn would make two
  // regions of it, which takes longer the more there are.
  void split(uint64_t x);
  // The range that starts at X becomes a part of the one before it, when the
  // two differ in nothing.
  void join(uint64_t x);
  // Makes [S, E) of the range IT a region; false if Unicorn cannot.
  bool addPiece(uint64_t s, uint64_t e, const Ranges::iterator &it);
  // Removes a region and its translations; the range stays.
  void removePiece(std::map<uint64_t, Piece>::iterator pt);
  // Too many regions: half of them goes, the oldest first. Those with code stay
  // as long as there are enough others: the program runs one of them, and their
  // translations would be lost.
  void dropPieces();
  // Unicorn gets the parts of [A, A + N) that are mapped and not regions yet.
  // False if there was none.
  bool touch(uint64_t a, uint64_t n);
  // Where the file ends in [X, END) of the range IT, in whole pages of the
  // host.
  uint64_t fileEnd(const Ranges::iterator &it, uint64_t x, uint64_t end);
  // A new mapping. It becomes a region at once unless it is large, there are
  // many, or it cannot be accessed.
  bool addRange(uint64_t addr, uint64_t size, const Range &r);
  // Unmaps the host pages of [p, p + n), which no range holds any more, except
  // those that a remaining one shares.
  void releaseHost(uint8_t *p, uint64_t n);
  // Removes the translations of the executable regions in [ADDR, ADDR + SIZE).
  // One region at a time: Unicorn takes the range as one piece of its memory.
  void removeCode(uint64_t addr, uint64_t size);
  // The loader has written to [S, E) of a range.
  void changed(const Ranges::iterator &it, uint64_t s, uint64_t e);
  void flushTlb();

  // --- memory.cpp ---

  // Whether [ADDR, ADDR + SIZE) is a mapping of whole pages of the program.
  static bool aligned(uint64_t addr, uint64_t size);
  // Zeros [p, p + n) of a plain range. The host pages that lie inside go back
  // to the host.
  static bool discardHost(uint8_t *p, uint64_t n);
  // Maps FD at OFF with HOSTPROT and FLAGS of the host and adds the range R.
  bool mapDescriptor(uint64_t addr, uint64_t size, int fd, uint64_t off,
                     int hostProt, int flags, Range r);
  // The handler of SIGBUS for the CPU that has mapped a file last; false: the
  // address is not of a file of the program.
  static bool onBusError(void *address);
  bool busError(uint8_t *p);
  // Puts the pages of the files back in place of the zeros.
  void showLostPages();

  // --- registers.cpp ---

  // The Unicorn register number for a role.
  int ucReg(Reg r);

  // --- run.cpp ---

  // The Timer of this process, started at the first use.
  Timer *timer();

  // The steps of run().
  // Adds the hooks that the run needs and starts the counter.
  void countRun(uint64_t count, bool own);
  Timer *armTimer(uint64_t timeoutUs);
  void disarmTimer(Timer *t);
  // E: the error of the run; returns that of the instruction after the hint.
  uc_err runAfterHint(uc_err e, uint64_t until);
  // Executes the instruction whose access a watchpoint has stopped.
  uc_err finishWatchedAccess(uint64_t until);
  // True when the run has used pages that a file no longer has: the fault F.
  bool takeLostPages(Fault &f);
  void describeFault(uc_err e, Fault &f);

  // --- hooks.cpp ---

  // The static functions on... are the hooks; USER is the UnicornCpu.
  // Adds or removes a hook. True when something changed.
  bool setHook(uc_hook &h, bool on, int type, void *fn);
  // Every block, and every instruction with a count: stops the run after a
  // kick() or at the end of the count.
  static void onBlock(uc_engine *u, uint64_t, uint32_t, void *user);
  static void onCount(uc_engine *u, uint64_t address, uint32_t, void *user);
  // Interrupts, which include the system calls of ARM.
  static void onIntr(uc_engine *u, uint32_t intno, void *user);
  // With --check-align, every access of arm64 (onMem64) or ARM32 (onMem32):
  // fails for an instruction that the hardware would not allow unaligned.
  static void onMem64(uc_engine *u, uc_mem_type, uint64_t address, int, int64_t,
                      void *user);
  static void onMem32(uc_engine *u, uc_mem_type, uint64_t address, int, int64_t,
                      void *user);
  // Runs after onMem32.
  static void onMem32Done(uc_engine *u, uc_mem_type, uint64_t, int, int64_t,
                          void *user);
  // x86_64 `syscall` (macho-runtime/syscalls/sys-x86_64.S)
  static void onSyscall(uc_engine *u, void *user);
  // arm64_32: Clang loads 4 byte constants with an 8 byte ldr and branches to
  // the result (indirect goto). The upper half is not part of the address: the
  // hardware takes 32 bit addresses. Unicorn does not, so a fetch from an
  // address above 4 GB continues at its low half when that is mapped (the run
  // is started again there). Data accesses above 4 GB are still faults.
  static bool onFetchHigh(uc_engine *u, uc_mem_type, uint64_t address, int,
                          int64_t, void *user);
  // Whether the Thumb halfword at ADDR seems to be the second half of a 32-bit
  // instruction. Only a first half is 0xe800 or higher, and an instruction
  // starts after any other halfword, so an odd number of such halfwords in
  // front of ADDR makes it one. Data in the code can mislead this.
  bool endsWideInstruction(uint64_t addr);
  // See HintResumes.
  static bool onInvalidInsn(uc_engine *, void *user);
  // After the error, the PC of ARM32 is that of the start of the translated
  // block, not of the faulting instruction: the hook sees the right one.
  static bool onInvalid(uc_engine *, uc_mem_type type, uint64_t address,
                        int size, int64_t value, void *user);
  // Adds the hooks that stay for the whole run of the program.
  void addHooks();

  // --- debug.cpp ---

  // The Unicorn register of a name of the debugger's target description, -1:
  // none.
  int debugRegId(const std::string &r);
  // The access is undone by the stop; run() then executes the instruction once
  // more.
  static void onWatch(uc_engine *u, uc_mem_type type, uint64_t address, int,
                      int64_t, void *user);
  // A breakpoint: stops the run, but not right after it was hit.
  static void onBreak(uc_engine *u, uint64_t address, uint32_t, void *user);

  // --- state ---

  Ranges ranges;
  std::map<uint64_t, Piece> pieces;
  uint64_t pieceCount = 0; // the age of the next one
  uint32_t fileCount = 0;  // the mmaps of files so far

  // A SIGBUS in the code of Unicorn: another process has cut a file after its
  // pages became a region (otherwise see touch). Unicorn cannot leave the
  // access. It goes on with a page of zeros, and the run ends soon.
  struct {
    // the address of the page, and where the page of the file is meanwhile
    void *zeros, *file;
  } lostPages[16];
  size_t lostCount = 0;
  uint64_t lostAddr = 0;   // of the first access
  uc_engine *uc = nullptr; // closed by the destructor
  ArchKind arch;
  CpuOptions opts;
  CpuHandler *handler; // system calls and interrupts of the program
  std::unique_ptr<PointerSigner> signer;   // while signatures are checked
  std::unique_ptr<SignedMinMaxFix> minMax; // arm64 and arm64_32

  // where the run has to start again: see onInvalid and onFetchHigh
  uint64_t restart = 0;

  // ARM32: how often onInvalidInsn went on after a hint since the last check in
  // run()
  uint64_t hintResumes = 0;

  // the instruction after a hint that run() has to check, ~0: none
  uint64_t hintCheck = ~0ull;

  // the address of the last invalid memory access (si_addr)
  uint64_t badAddr = 0;
  uint64_t badPc = 0; // and the pc of the access, 0: none

  // a Fail raised in a hook: rethrown by run()
  std::unique_ptr<Fail> pending;
  uint64_t keepLo = 0, keepHi = 0; // keepRunningIn

  // onCount, while a run has a count and a range to keep
  uc_hook countHook = 0;
  uint64_t counted = 0, budget = 0;

  // onBlock, in the runs without onCount once kick() is used
  uc_hook blockHook = 0;
  bool kicks = false; // allowKicks
  std::atomic<bool> kicked{false};
  Timer *timerState = nullptr;     // null until a run has a time limit
  std::map<uint64_t, uc_hook> bps; // breakpoints of the debugger
  uint64_t skipAt = ~0ull, hitAt = ~0ull;

  // watchpoints: address, length, type
  std::map<std::tuple<uint64_t, uint64_t, int>, uc_hook> wps;
  uint64_t watchAddr = 0;
  int watchType = 0;      // of the access that hit a watchpoint, 0: none
  bool watchMute = false; // the instruction of the access runs again
  // the registers at the access, null without a watchpoint
  uc_context *watchRegs = nullptr;
};

#endif // OSXCROSS_MACHO_RUN_CPU_UNICORN_UNICORN_H
