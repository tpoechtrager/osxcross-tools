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

// UnicornCpu: a run with its time limit and count, and its fault.
#include "unicorn.h"
#include <thread>

namespace {

// Fault table of Unicorn errors.
bool faultFor(uc_err e, Fault &f) {
  struct {
    uc_err e;
    int code;
    const char *text;
  } t[] = {
      {UC_ERR_INSN_INVALID, EXIT_UNDEFINED, "undefined instruction"},
      {UC_ERR_READ_UNMAPPED, EXIT_READ_FAULT, "read from unmapped memory"},
      {UC_ERR_WRITE_UNMAPPED, EXIT_WRITE_FAULT, "write to unmapped memory"},
      {UC_ERR_FETCH_UNMAPPED, EXIT_FETCH_FAULT,
       "instruction fetch from unmapped memory"},
      {UC_ERR_READ_PROT, EXIT_PROT_FAULT, "read from protected memory"},
      {UC_ERR_WRITE_PROT, EXIT_PROT_FAULT, "write to read-only memory"},
      {UC_ERR_FETCH_PROT, EXIT_PROT_FAULT,
       "instruction fetch from non-executable memory"},
      {UC_ERR_READ_UNALIGNED, EXIT_ALIGN_FAULT, "unaligned read"},
      {UC_ERR_WRITE_UNALIGNED, EXIT_ALIGN_FAULT, "unaligned write"},
      {UC_ERR_FETCH_UNALIGNED, EXIT_ALIGN_FAULT, "unaligned instruction fetch"},
      {UC_ERR_EXCEPTION, EXIT_OTHER_EXCEPTION, "CPU exception"},
  };

  for (auto &x : t) {
    if (x.e == e) {
      f.code = x.code;
      f.text = x.text;

      // The signal of Darwin: an unmapped address is SIGSEGV (SEGV_MAPERR), a
      // protected one SIGBUS (BUS_ADRERR), as xnu maps KERN_INVALID_ADDRESS and
      // KERN_PROTECTION_FAILURE.
      if (e == UC_ERR_INSN_INVALID) {
        f.sig = 4; // SIGILL, ILL_ILLOPC
        f.sigCode = 1;
      } else if (e == UC_ERR_READ_UNMAPPED || e == UC_ERR_WRITE_UNMAPPED ||
                 e == UC_ERR_FETCH_UNMAPPED) {
        f.sig = 11;
        f.sigCode = 1;
      } else if (e == UC_ERR_READ_PROT || e == UC_ERR_WRITE_PROT ||
                 e == UC_ERR_FETCH_PROT) {
        f.sig = 10;
        f.sigCode = 2;
      }

      return true;
    }
  }

  f.code = EXIT_INTERNAL;
  f.text = std::string("emulator error: ") + ucf->strerror(e);
  return false;
}

} // namespace

void UnicornCpu::stop() { ucf->emu_stop(uc); }

void UnicornCpu::kick() { kicked = true; }

void UnicornCpu::allowKicks() {
  if (!kicks) {
    kicks = true;
    ucf->emu_stop(uc); // the current run has no onBlock yet
  }
}

bool UnicornCpu::takeRestart(uint64_t &pc) {
  if (!restart)
    return false;

  pc = restart;
  restart = 0;
  return true;
}

bool UnicornCpu::keepRunningIn(uint64_t lo, uint64_t hi) {
  keepLo = lo;
  keepHi = hi;
  return true;
}

void UnicornCpu::countRun(uint64_t count, bool own) {
  // With a range to keep, the instructions are counted by onCount instead of
  // Unicorn's counter: a run that ends inside the range then goes on in the
  // same uc_emu_start, and not in many short runs of the caller.
  bool changed = setHook(countHook, own, UC_HOOK_CODE, (void *)onCount);
  changed |= setHook(blockHook, kicks && !own, UC_HOOK_BLOCK, (void *)onBlock);

  // the blocks translated before do not call the hooks, or still call the one
  // removed
  if (changed)
    ucf->ctl(uc, UC_CTL_WRITE(UC_CTL_TB_FLUSH, 0));

  counted = 0;
  budget = count;
}

UnicornCpu::Timer *UnicornCpu::armTimer(uint64_t timeoutUs) {
  Timer *t = timer();
  std::lock_guard<std::mutex> lk(t->mu);
  t->deadline =
      std::chrono::steady_clock::now() + std::chrono::microseconds(timeoutUs);
  t->armed = true;
  t->cv.notify_one();
  return t;
}

void UnicornCpu::disarmTimer(Timer *t) {
  if (t->pid == getpid()) {
    std::lock_guard<std::mutex> lk(t->mu);
    t->armed = false;
  } else {
    // a fork() of the program in the run: the thread is the parent's, the child
    // starts its own
    timerState = nullptr;
  }
}

// onInvalidInsn went on many times. Run the instruction after the hint
// alone: if it is the invalid one, it fails again. If not, the run ends
// early without a fault, and the caller goes on from there.
uc_err UnicornCpu::runAfterHint(uc_err e, uint64_t until) {
  if (e == UC_ERR_INSN_INVALID && !pending) {
    // Blocks from a run without a count do not count, and would run on.
    ucf->ctl(uc, UC_CTL_WRITE(UC_CTL_TB_FLUSH, 0));
    e = ucf->emu_start(uc, reg(Reg::PC), until, 0, 1);
  }

  hintCheck = ~0ull;
  hintResumes = 0;
  return e;
}

// The stop in the hook of a watchpoint undoes the access: the pc is that of
// the instruction. Run it once more, so that the debugger sees the access
// done, as on x86.
uc_err UnicornCpu::finishWatchedAccess(uint64_t until) {
  int wt = watchType;
  uint64_t wa = watchAddr, pc = reg(Reg::PC);
  watchMute = true;
  uc_err e = UC_ERR_OK;

  // The registers from before the access. The CPSR stays with the IT state of
  // the stop.
  if (watchRegs) {
    uint32_t cpsr = 0;

    if (arch == ARCH_ARM32)
      ucf->reg_read(uc, UC_ARM_REG_CPSR, &cpsr);

    ucf->context_restore(uc, watchRegs);

    if (arch == ARCH_ARM32)
      ucf->reg_write(uc, UC_ARM_REG_CPSR, &cpsr);
  }

  // kick() can end a run before the instruction
  for (int i = 0; i < 2 && e == UC_ERR_OK && reg(Reg::PC) == pc; i++) {
    skipAt = pc & ~1ull;
    e = ucf->emu_start(uc, pc, until, 0, 1);
  }

  watchMute = false;
  watchType = wt;
  watchAddr = wa;
  return e;
}

bool UnicornCpu::takeLostPages(Fault &f) {
  if (!lostCount)
    return false;

  showLostPages();
  filesCut();
  f.code = EXIT_READ_FAULT;
  f.text = BehindEnd;
  f.sig = 10;
  f.sigCode = 2;
  f.addr = lostAddr;
  f.access = 0;
  return true;
}

// The fault of a run that ended with the error E.
void UnicornCpu::describeFault(uc_err e, Fault &f) {
  faultFor(e, f);
  f.addr = e == UC_ERR_INSN_INVALID ? reg(Reg::PC) & ~1ull : badAddr;
  f.access = e == UC_ERR_READ_UNMAPPED || e == UC_ERR_READ_PROT ||
                     e == UC_ERR_READ_UNALIGNED
                 ? 1
             : e == UC_ERR_WRITE_UNMAPPED || e == UC_ERR_WRITE_PROT ||
                     e == UC_ERR_WRITE_UNALIGNED
                 ? 2
             : e == UC_ERR_FETCH_UNMAPPED || e == UC_ERR_FETCH_PROT ||
                     e == UC_ERR_FETCH_UNALIGNED
                 ? 3
                 : 0;

  auto it = rangeAt(badAddr);

  if (f.sig == 11 && it != ranges.end() && it->second.file) {
    f.text = BehindEnd;
    f.sig = 10;
    f.sigCode = 2;
  }

  if (badPc && e != UC_ERR_INSN_INVALID && e != UC_ERR_FETCH_UNMAPPED &&
      e != UC_ERR_FETCH_PROT) {
    // The pc of the same instruction again: 32-bit ARM keeps its IT state,
    // which writing the pc clears.
    const uint64_t cpsr = arch == ARCH_ARM32 ? reg(Reg::CPSR) : 0;
    setReg(Reg::PC, badPc);

    if (arch == ARCH_ARM32)
      setReg(Reg::CPSR, cpsr);
  }
}

bool UnicornCpu::run(uint64_t start, uint64_t until, uint64_t timeoutUs,
                     uint64_t count, Fault &f) {
  pending.reset();
  restart = 0;
  badPc = 0;
  hitAt = ~0ull;
  watchType = 0;

  if (skipAt != (start & ~1ull))
    skipAt = ~0ull;

  const bool own = count && keepLo < keepHi;
  countRun(count, own);

  Timer *t = timeoutUs ? armTimer(timeoutUs) : nullptr;

  uc_err e = ucf->emu_start(uc, start, until, 0, own ? 0 : count);

  if (hintCheck != ~0ull)
    e = runAfterHint(e, until);

  if (watchType && e == UC_ERR_OK && !pending)
    e = finishWatchedAccess(until);

  skipAt = ~0ull;

  const bool lost = takeLostPages(f);

  if (minMax)
    minMax->finish(e == UC_ERR_OK && !pending, reg(Reg::PC));

  if (t)
    disarmTimer(t);

  if (pending) {
    std::unique_ptr<Fail> p = std::move(pending);
    throw *p;
  }

  // The TLB entry that Unicorn filled for the access stays, and the next
  // access would not be checked.
  if (e == UC_ERR_READ_PROT || e == UC_ERR_WRITE_PROT || e == UC_ERR_FETCH_PROT)
    flushTlb();

  if (lost)
    return false;

  if (e != UC_ERR_OK) {
    describeFault(e, f);
    return false;
  }

  return true;
}

UnicornCpu::Timer *UnicornCpu::timer() {
  if (!timerState) {
    Timer *t = new Timer;
    t->pid = getpid();
    std::thread([t, u = uc] {
      std::unique_lock<std::mutex> lk(t->mu);

      for (;;) {
        if (t->quit) {
          lk.unlock();
          delete t;
          return;
        }

        if (!t->armed) {
          t->cv.wait(lk);
        } else if (t->cv.wait_until(lk, t->deadline) ==
                       std::cv_status::timeout &&
                   t->armed &&
                   std::chrono::steady_clock::now() >= t->deadline) {
          t->armed = false;
          ucf->emu_stop(u);
        }
      }
    }).detach();
    timerState = t;
  }

  return timerState;
}
