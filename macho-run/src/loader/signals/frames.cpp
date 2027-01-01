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

#include "core/machine.h"
#include "core/scheduler.h"
#include "signals/numbers.h"
#include "signals/signals.h"
#include "guest/darwin-errors.h"
#include <algorithm>
#include <cstring>
#include <vector>

using namespace signums;

namespace {
// Darwin's layouts (64-bit / 32-bit programs).
struct Layout {
  uint64_t infoSize, infoAddr, infoValue;
  uint64_t ucSize, ucStack, ucLink, ucMcsize, ucMcontext;
  uint64_t mcSize, ssOff;
  int nregs;
};

const Layout &layout(const ArchInfo &ai) {
  static const Layout Arm64 = {104, 24, 32, 56, 8, 32, 40, 48, 816, 16, 34};
  static const Layout Arm64Ilp32 = {64, 24, 28, 32, 8, 20, 24, 28, 816, 16, 34};
  static const Layout X64 = {104, 24, 32, 56, 8, 32, 40, 48, 712, 16, 21};
  static const Layout Arm32 = {64, 24, 28, 32, 8, 20, 24, 28, 340, 12, 17};
  static const Layout I386 = {64, 24, 28, 32, 8, 20, 24, 28, 600, 12, 16};
  return ai.x86   ? (ai.ws == 8 ? X64 : I386)
         : ai.a64 ? (ai.ws == 8 ? Arm64 : Arm64Ilp32)
                  : Arm32;
}

// The width of a register in the thread state of the mcontext (arm64 and
// arm64_32: 8, cpsr 4).
int regWidth(const ArchInfo &ai) {
  return ai.a64 || (ai.x86 && ai.ws == 8) ? 8 : 4;
}

void put(std::vector<uint8_t> &b, uint64_t off, uint64_t v, int n) {
  memcpy(&b[off], &v, n);
}

uint64_t get(const std::vector<uint8_t> &b, uint64_t off, int n) {
  uint64_t v = 0;
  memcpy(&v, &b[off], n);
  return v;
}
} // namespace

// Below the stack pointer, or at the top of the alternate stack with
// SA_ONSTACK (FLAGS of the action) when the thread is not on it.
Signals::FramePlace Signals::placeFrame(const Thread &t, uint32_t flags) {
  const ArchInfo &ai = m.arch();
  const Layout &offsets = layout(ai);
  Cpu &c = m.cpu();

  uint64_t sp = c.reg(Reg::SP) & ai.mask;
  bool altOn = t.altSize && !(t.altFlags & D_SS_DISABLE);
  const bool wasOnAlt = altOn && sp - t.altSp < t.altSize;
  bool onAlt = wasOnAlt, switched = false;
  uint64_t top = sp - 128; // the red zone of x86_64 and arm64

  if ((flags & D_SA_ONSTACK) && altOn && !onAlt) {
    top = t.altSp + t.altSize;
    onAlt = switched = true;
  }

  uint64_t mc = (top - offsets.mcSize) & ~15ull;
  uint64_t uc = (mc - offsets.ucSize) & ~15ull;
  uint64_t info = (uc - offsets.infoSize) & ~15ull;

  return {top, info, uc, mc, wasOnAlt, switched};
}

void Signals::signalInfo(int sig, const Info &i, std::vector<uint8_t> &bi) {
  const ArchInfo &ai = m.arch();
  const Layout &offsets = layout(ai);
  Cpu &c = m.cpu();
  const int ws = ai.ws;

  // xnu's sendsig: si_addr is the pc for a signal that is not a fault, and
  // si_status the signal number for one that kill, raise, a timer or a write to
  // a pipe without a reader sent (macOS 26; W_EXITCODE(signum, 0) in xnu's
  // kill).
  uint64_t pc = c.reg(Reg::PC) & ai.mask & (ai.a64 || ai.x86 ? ~0ull : ~1ull);
  int status = i.status;

  if (!i.fault && sig != D_CHLD)
    status = sig;

  put(bi, 0, sig, 4);
  put(bi, 8, i.code, 4);
  put(bi, 12, i.pid, 4);
  put(bi, 16, i.uid, 4);
  put(bi, 20, status, 4);
  put(bi, offsets.infoAddr, i.fault ? i.addr : pc, ws);
  put(bi, offsets.infoValue, i.value, ws);
}

void Signals::userContext(const Thread &t, const FramePlace &at, uint32_t saved,
                          std::vector<uint8_t> &bu) {
  const ArchInfo &ai = m.arch();
  const Layout &offsets = layout(ai);
  const int ws = ai.ws;

  // uc_onstack and SS_ONSTACK: whether the interrupted code ran on the
  // alternate stack; uc_stack: the stack pointer of the frame and the size of
  // the alternate stack when the signal switched to it (sendsig_fill_uctx of
  // xnu).
  put(bu, 0, at.wasOnAlt, 4);
  put(bu, 4, saved, 4);
  put(bu, offsets.ucStack, at.info, ws);
  put(bu, offsets.ucStack + ws, at.switched ? t.altSize : 0, ws);
  put(bu, offsets.ucStack + 2 * ws, at.wasOnAlt ? D_SS_ONSTACK : 0, 4);
  put(bu, offsets.ucMcsize, offsets.mcSize, ws);
  put(bu, offsets.ucMcontext, at.mc, ws);
}

void Signals::machineContext(int sig, const Info &i,
                             const std::vector<uint64_t> &st,
                             std::vector<uint8_t> &bm) {
  const ArchInfo &ai = m.arch();
  const Layout &offsets = layout(ai);

  // The exception state: the fault address in far (arm64: __far at 0; ARM:
  // __far at 8; x86: __faultvaddr at 8).
  const int rw = regWidth(ai);

  if (sig == D_SEGV || sig == D_BUS) {
    put(bm, ai.a64 ? 0 : 8, i.addr, rw);

    // The kind of access, which AddressSanitizer reports (READ or WRITE).
    // x86_64: __trapno T_PGFLT (14) at 0 and the page fault error code in __err
    // at 4 (user mode, write, protection: 4, 2, 1; a null read is 4 and a null
    // write 6 on macOS 26). arm64: __esr at 8 with the class of a data or
    // instruction abort from EL0 (0x24 or 0x20), IL and WnR (bit 6); its fault
    // status code stays 0.
    if (i.access && ai.x86 && ai.wide) {
      put(bm, 0, 14, 2);
      put(bm, 4, 4 | (i.access == 2 ? 2 : 0) | (i.code == 2 ? 1 : 0), 4);
    } else if (i.access && ai.a64) {
      put(bm, 8,
          (i.access == 3 ? 0x20u : 0x24u) << 26 | 1u << 25 |
              (i.access == 2 ? 1u << 6 : 0),
          4);
    }
  }

  for (int r = 0; r < offsets.nregs && r < (int)st.size(); r++) {
    // cpsr is 4 bytes
    put(bm, offsets.ssOff + rw * r, st[r], ai.a64 && r == 33 ? 4 : rw);
  }

  // __opaque_flags behind cpsr: __DARWIN_ARM_THREAD_STATE64_FLAGS_NO_PTRAUTH,
  // fp, lr, sp and pc are not signed for the accessors of
  // <mach/arm/_structs.h>.
  if (m.arm64e())
    put(bm, offsets.ssOff + 33 * 8 + 4, 1, 4);
}

// The frame: siginfo_t, ucontext_t and the mcontext below the stack pointer (or
// at the top of the alternate stack), each 16 byte aligned. The handler gets
// them as on Darwin: handler(sig, info, uc).
bool Signals::deliver(Thread &t, int sig, const Info &i) {
  const ArchInfo &ai = m.arch();
  const Layout &offsets = layout(ai);
  Cpu &c = m.cpu();
  const Action a = act[sig];
  std::vector<uint64_t> st = c.threadState();

  if (ai.a64) {
    // a function may have signed it already; sigreturn restores the signature
    st[LR] = c.stripPointer(st[LR]);
  }

  const FramePlace at = placeFrame(t, a.flags);
  std::vector<uint8_t> bi(offsets.infoSize), bu(offsets.ucSize),
      bm(offsets.mcSize);
  signalInfo(sig, i, bi);

  // The handler runs with the current mask (that of sigsuspend) and the
  // handler's; uc_sigmask is the one to return to.
  const uint32_t current = t.mask;
  uint32_t saved = t.hasSaved ? t.savedMask : t.mask;
  t.hasSaved = false;

  userContext(t, at, saved, bu);
  machineContext(sig, i, st, bm);

  if (!c.write(at.info, bi.data(), bi.size()) ||
      !c.write(at.uc, bu.data(), bu.size()) ||
      !c.write(at.mc, bm.data(), bm.size())) {
    // xnu sends SIGILL when it cannot write the frame, as after a stack
    // overflow without an alternate stack.
    throw Fail(EXIT_WRITE_FAULT,
               fmt("cannot write the frame of signal %d below 0x%llx, ", sig,
                   (unsigned long long)at.top) +
                   m.where(),
               4);
  }

  m.scheduler().handlerStarted();

  Frame f = {at.uc, c.contextSave()};
  t.frames.push_back(f);

  // handlers left with longjmp: their frames are gone
  if (t.frames.size() > 64) {
    c.contextFree(t.frames.front().ctx);
    t.frames.erase(t.frames.begin());
  }

  t.mask = (current | a.mask | (a.flags & D_SA_NODEFER ? 0 : bit(sig))) &
           ~Unblockable;

  // SA_RESETHAND: the handler becomes SIG_DFL and SA_SIGINFO and SA_NODEFER go;
  // the mask, SA_ONSTACK and SA_RESTART stay. xnu's postsig does not reset
  // SIGILL and SIGTRAP.
  if ((a.flags & D_SA_RESETHAND) && sig != D_ILL && sig != D_TRAP) {
    act[sig].handler = 0;
    act[sig].flags &= ~(uint32_t)(D_SA_SIGINFO | D_SA_NODEFER);
    setHostAction(sig);
  }

  // The handler does not start inside the IT block of the interrupted code (32
  // bit ARM), nor with the direction flag set (x86, as its ABI wants).
  if (!ai.a64)
    c.setReg(Reg::CPSR,
             c.reg(Reg::CPSR) & ~(ai.x86 ? 0x400ull : 0x0600fc00ull));

  // the handler does not take over an exclusive load of the interrupted code
  if (!c.realThreads())
    m.scheduler().clearMonitor();

  c.setReg(Reg::PC, tramp);
  c.setReg(Reg::ARG0, a.handler);
  c.setReg(Reg::ARG1, sig);
  c.setReg(Reg::ARG2, at.info);
  c.setReg(Reg::ARG3, at.uc);
  c.setReg(Reg::SP, at.info);
  return true;
}

void Signals::sigreturn(Thread &t) {
  const ArchInfo &ai = m.arch();
  const Layout &offsets = layout(ai);
  Cpu &c = m.cpu();
  uint64_t uc = t.returnUc;
  t.returnUc = 0;
  bool restored = false;

  for (size_t k = t.frames.size(); k-- > 0;) {
    if (t.frames[k].uc == uc) {
      c.contextRestore(t.frames[k].ctx);

      for (size_t j = k; j < t.frames.size(); j++)
        c.contextFree(t.frames[j].ctx);

      t.frames.resize(k);
      restored = true;
      break;
    }
  }

  std::vector<uint8_t> bu(offsets.ucSize), bm(offsets.mcSize);

  if (!c.read(uc, bu.data(), bu.size()) ||
      !c.read(get(bu, offsets.ucMcontext, ai.ws), bm.data(), bm.size())) {
    throw Fail(EXIT_READ_FAULT, fmt("sigreturn: no context at 0x%llx, ",
                                    (unsigned long long)uc) +
                                    m.where());
  }

  std::vector<uint64_t> st(offsets.nregs);
  const int rw = regWidth(ai);

  for (int r = 0; r < offsets.nregs; r++)
    st[r] = get(bm, offsets.ssOff + rw * r, ai.a64 && r == 33 ? 4 : rw);

  if (ai.a64 && restored)
    st[LR] = keepSignature(c, c.threadState()[LR], st[LR]);

  c.setThreadState(st);

  if (!c.realThreads())
    m.scheduler().clearMonitor();

  t.mask = (uint32_t)get(bu, 4, 4) & ~Unblockable;
  masksChanged();
}
