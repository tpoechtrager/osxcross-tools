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

// The native runner: the program runs on the CPU of the host in a helper
// process
// (native-runner/helper.c). This process keeps the memory of the program (one
// memfd per mapping, mapped here and, through SCM_RIGHTS, into the helper) and
// answers the system calls that the helper traps with seccomp. The registers
// are the slots of the register block of the system call that is running.
#ifdef __linux__
#include <signal.h>
#include <stdio.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#include "cpu/cpu.h"
#include "cpu/host-features.h"
#include "support/terminal-settings.h"

#include "native.h"

namespace native {
// Up to 4 GB: a 64-bit kernel puts the stack and the vdso of the helper there.
const Area Area32 = {Helper32Base, 1ull << 32};

const Area Area64 = {0x4000000000ull, 0x4001000000ull};

const Slots SlotsA32 = {18, 4, 15, 14, 13, 7, 12, {0, 1, 2, 3, 4, 5}, 0};

const Slots SlotsA64 = {34, 8, 32, 30, 31, 29, 16, {0, 1, 2, 3, 4, 5}, 0};

// x86_64: rax, rdi, rsi, rdx, r10, r8, r9, rsp, rcx, r11, rip, rbx, rbp,
// r12-r15, rflags; the role LR is the stack pointer.
const Slots SlotsX86 = {18, 8, 10, 7, 7, 12, 0, {1, 2, 3, 4, 5, 6}, 0};

// i386: eax, ecx, edx, ebx, esi, edi, ebp, esp, eip, eflags.
const Slots SlotsI386 = {10, 4, 8, 7, 7, 6, 0, {1, 2, 3, 4, 5, 6}, 0};

double nowS() {
  timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec + ts.tv_nsec * 1e-9;
}

__thread NativeCpu::Channel *NativeCpu::currentChannel = nullptr;

__thread std::unique_lock<std::mutex> *NativeCpu::currentLock = nullptr;

NativeCpu::NativeCpu(ArchKind arch, const std::vector<std::string> &argv,
                     CpuHandler *h, bool realThreads)
    : handler(h), x86(arch == ARCH_X86_64), i386(arch == ARCH_I386),
      real(realThreads), programArgv(argv) {
#ifdef __linux__
  if (!real)
    affinity.reset(new RunnerAffinity);
#endif

  if (arch == ARCH_X86_64) {
    slots = &SlotsX86;
    helper = "x86_64";
    area = Area64;
  } else if (arch == ARCH_I386) {
    slots = &SlotsI386;
    helper = "i386";
    area = Area32;
  } else if (arch == ARCH_ARM32) {
    slots = &SlotsA32;
    helper = "arm";
    area = Area32;
  } else {
    slots = &SlotsA64;
    helper = "arm64";
    area = Area64;
  }

  mainChannel.regs.assign(slots->nregs, 0);
  channels[mainChannel.id] = &mainChannel;
  wordMask = slots->wsize == 8 ? ~0ull : 0xffffffffull;
  programWordSize = arch == ARCH_ARM64_32 ? 4 : slots->wsize;

  if (arch == ARCH_ARM64_32)
    ops.push_back({ADDR32, 0, 0, 0, -1, false, nullptr, false});

  startPatches();
  startCounters();

  // the helper starts now, while the loader parses and maps; run() reports a
  // failure
  try {
    launch();
  } catch (Fail &) {
    setHelper(-1);
  }
}

const Slots *NativeCpu::a64Slots() { return &SlotsA64; }

NativeCpu::~NativeCpu() {
  killHelper();

  if (mainChannel.sock >= 0)
    close(mainChannel.sock);

  for (auto &e : ops)
    if (e.owned)
      close(e.fd);

  for (auto &kv : regions)
    release(kv.second);
}

void NativeCpu::stop() {
  // exit or abort of a thread: the program ends, all its threads with it
  if (real) {
    ended = exited = true;
    killHelper(false);
    wakeAll();
    return;
  }

  stopped = true;
}

void NativeCpu::kick() {
  std::lock_guard<std::mutex> l(kickLock);

  if (started)
    signalHelperLocked(SIGALRM); // the helper reports the end of a time slice
}

void NativeCpu::setHelper(pid_t p) {
  std::lock_guard<std::mutex> l(kickLock);
  pid = p;
  terminal::setHelper(p);
}

// The record of the thread ID, or -1 when it has ended.
void NativeCpu::setRecord(uint64_t id, int number) {
  std::lock_guard<std::mutex> l(kickLock);

  if (number < 0)
    records.erase(id);
  else
    records[id] = number;
}

// A signal for the whole helper goes to any of its threads that does not block
// SIGALRM, mostly the first one; a thread that loops on calls that the helper
// serves itself (mrun_fwait) would rarely get it.
void NativeCpu::kickThread(uint64_t id) {
  if (real) {
    std::lock_guard<std::mutex> l(kickLock);
    auto it = records.find(id);

    if (it != records.end()) {
      const int tid =
          (int)__atomic_load_n(&record(it->second)->tid, __ATOMIC_ACQUIRE);

      if (tid && pid > 0 && helperRuns())
        syscall(SYS_tgkill, pid, tid, SIGALRM);
    }

    return;
  }

  kick();
}

// From the timer thread: every thread reports the next interruption, wherever
// it is.
void NativeCpu::newSignal() {
  if (shared) {
    uint32_t *n = lastSignal();

    if (!__atomic_add_fetch(n, 1, __ATOMIC_SEQ_CST))
      __atomic_add_fetch(n, 1, __ATOMIC_SEQ_CST);
  }
}

uint32_t NativeCpu::signalNumber() const {
  return shared ? __atomic_load_n(lastSignal(), __ATOMIC_SEQ_CST) : 0;
}

void NativeCpu::holdSignal(uint64_t id, uint32_t number) {
  if (Channel *ch = real ? findThread(id) : nullptr)
    __atomic_store_n(&record(*ch)->held, number, __ATOMIC_SEQ_CST);
}

bool NativeCpu::run(uint64_t start, uint64_t, uint64_t timeoutUs,
                    uint64_t count, Fault &fault) {
  // Instruction counts do not exist natively; the time limit does.
  double deadline = timeoutUs ? nowS() + timeoutUs * 1e-6 : 0;
  stopped = false;
  started = true;

  if (pid == -1)
    launch();

  if (count != sliceUs) {
    sliceUs = count;
    ops.push_back({SET_SLICE, count, 0, 0, -1, false, nullptr, false});
  }

  mainChannel.regs[slots->pc] = start & wordMask;
  pushName();

  try {
    sendBlock(mainChannel);

    for (;;) {
      uint64_t kind;

      RecvResult rr = recvBlock(mainChannel, deadline, kind);

      if (rr == HELPER_ENDED)
        helperEnded();

      if (rr == TIMED_OUT) {
        killHelper(false);
        return true;
      } // time limit: the caller reports it

      if (kind == TRAP_SLICE_END)
        return true; // the scheduler decides which thread goes on

      if (kind == TRAP_FAULT && fixFault(mainChannel)) {
        sendBlock(mainChannel);
        continue;
      }

      if (kind == TRAP_FAULT) {
        fault = faultOf(mainChannel);
        return false; // the helper waits for the registers of a signal handler
      }

      trapped();

      if (stopped) {
        // the helper waits for the next block; the destructor ends it
        return true;
      }

      sendBlock(mainChannel);
    }
  } catch (...) {
    killHelper(false);
    throw;
  }
}

// The instruction that the helper trapped: syscall, int $0x80 or svc.
void NativeCpu::trapped() {
  syncMemory();

  if (x86)
    handler->syscallInsn();
  else if (i386)
    handler->interrupt(0x80);
  else
    handler->interrupt(2);
}
} // namespace native

uint64_t hostLowestAddress() {
  static const uint64_t Lowest = [] {
    unsigned long long v = 0;
    FILE *f = fopen("/proc/sys/vm/mmap_min_addr", "r");

    if (f) {
      if (fscanf(f, "%llu", &v) != 1)
        v = 0;

      fclose(f);
    }

    return (uint64_t)v;
  }();
  return Lowest;
}

std::unique_ptr<Cpu> makeNativeCpu(ArchKind arch,
                                   const std::vector<std::string> &argv,
                                   CpuHandler *h, bool real) {
  if (!nativeHostRuns(arch)) {
    const std::string program =
        argv[0] + ": --native runs " + archInfo(arch).name + " programs ";

    if (sizeof(void *) == 4 && archInfo(arch).wide)
      throw Fail(EXIT_BAD_IMAGE, program + "with a 64-bit macho-run only");

    utsname u;
    uname(&u);
    throw Fail(EXIT_BAD_IMAGE, program + "on " +
                                   (archInfo(arch).x86 ? "x86" : "aarch64") +
                                   " hosts only, this one is " + u.machine);
  }

  return std::unique_ptr<Cpu>(new native::NativeCpu(arch, argv, h, real));
}

#else
// other hosts: the native mode needs seccomp, memfd and Linux system calls;
// driver/options.cpp rejects --native.

#include "cpu/cpu.h"
#include "guest/darwin-errors.h"
#include "support/bytes.h"

uint64_t hostLowestAddress() { return 0; }

std::unique_ptr<Cpu> makeNativeCpu(ArchKind, const std::vector<std::string> &,
                                   CpuHandler *, bool) {
  throw Fail(EXIT_BAD_IMAGE, "--native needs a Linux host");
}

#endif
