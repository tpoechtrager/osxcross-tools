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

// The registers, contexts and faults of the threads of a native program.

#ifdef __linux__
#include "native.h"
#include <cstddef>
#include <cstring>
#include <signal.h>

namespace native {
uint64_t NativeCpu::regVal(int slot) const {
  return slot >= 0 ? (currentChannel ? currentChannel->regs[slot]
                                     : mainChannel.regs[slot])
                   : 0;
}

uint64_t NativeCpu::reg(Reg r) {
  int s = slotOf(r);
  return s < 0 ? 0 : channel().regs[s];
}

void NativeCpu::setReg(Reg r, uint64_t v) {
  int s = slotOf(r);

  if (s >= 0)
    channel().regs[s] = v & wordMask;
}

void NativeCpu::setResultHigh(uint64_t v) {
  channel().highResult = true;
  setReg(Reg::ARG1, v);
}

// As on macOS: a call writes its result when it ends, over an earlier
// thread_set_state. A later one replaces the result too.
void NativeCpu::joinState(Channel &ch, uint64_t kind) {
  const bool high = ch.highResult;
  ch.highResult = false;

  // TRAP_STOP: a futex wait of the helper, which is over
  if ((kind != TRAP_SYSCALL && kind != TRAP_STOP) || ch.newState.empty())
    return;

  std::vector<uint64_t> regs = ch.regs;
  changeState(regs, ch.newState);
  regs[slots->ret] = ch.regs[slots->ret];

  if (high)
    regs[slots->a[1]] = ch.regs[slots->a[1]];

  ch.regs = regs;
  ch.newState.clear();
  setStop(ch);
}

// The slots of the register block in the order of Darwin's thread state (see
// Cpu::threadState); -1: not in the block (the helper keeps it in the context).
static int stateSlot(bool x86, bool i386, int i) {
  if (x86) {
    static const int SlotOfState[21] = {0, 11, 8,  3,  1,  2,  12, 7,  5,  6, 4,
                                        9, 13, 14, 15, 16, 10, 17, -1, -1, -1};
    return SlotOfState[i];
  }

  // eax, ebx, ecx, edx, edi, esi, ebp, esp, ss, eflags, eip, cs, ds, es, fs, gs
  if (i386) {
    static const int SlotOfState[16] = {0,  3, 1, 2,  5,  4,  6,  7,
                                        -1, 9, 8, -1, -1, -1, -1, -1};
    return SlotOfState[i];
  }

  return i; // ARM and arm64: the same order
}

std::vector<uint64_t> NativeCpu::threadState() {
  return stateOf(channel().regs);
}

void NativeCpu::setThreadState(const std::vector<uint64_t> &v) {
  changeState(channel().regs, v);
}

std::vector<uint64_t>
NativeCpu::stateOf(const std::vector<uint64_t> &regs) const {
  bool a32 = slots->wsize == 4 && !i386;
  std::vector<uint64_t> v(x86 ? 21 : i386 ? 16 : a32 ? 17 : 34);

  for (size_t i = 0; i < v.size(); i++) {
    int s = stateSlot(x86, i386, (int)i);
    v[i] = s < 0 ? 0 : regs[s];
  }

  if (a32) { // the Thumb bit of the pc is the T bit of the CPSR
    v[16] = (v[16] & ~0x20ull) | (v[15] & 1) << 5;
    v[15] &= ~1ull;
  }

  return v;
}

void NativeCpu::changeState(std::vector<uint64_t> &regs,
                            const std::vector<uint64_t> &v) const {
  bool a32 = slots->wsize == 4 && !i386;

  for (size_t i = 0; i < v.size(); i++) {
    int s = stateSlot(x86, i386, (int)i);

    if (s >= 0)
      regs[s] = v[i] & wordMask;
  }

  if (a32 && v.size() > 16)
    regs[15] = (v[15] & ~1ull) | (v[16] >> 5 & 1);
}

// The fault of a TRAP_FAULT message as Darwin reports it: SEGV_ACCERR (a
// protected page) is SIGBUS there.
Fault NativeCpu::faultOf(const Channel &c) {
  int sig = (int)c.fault[0], code = (int)c.fault[1];
  Fault f = {EXIT_INTERNAL,
             std::string("program terminated by ") + sigName(sig)};
  f.addr = c.fault[2] & wordMask;
  f.access = (int)c.fault[3];

  switch (sig) {
  case SIGSEGV:
    f.code = EXIT_READ_FAULT;
    f.sig = code == SEGV_ACCERR ? 10 : 11;
    f.sigCode = code == SEGV_ACCERR ? 2 : 1;
    break;

  case SIGBUS:
    f.code = EXIT_READ_FAULT;
    f.sig = 10;
    f.sigCode = code == BUS_ADRALN ? 1 : 2;
    break;

  case SIGILL:
    f.code = EXIT_UNDEFINED;
    f.sig = 4;
    f.sigCode = 1;
    break;

  // FPE_INTDIV 1 -> 7, FPE_INTOVF 2 -> 8, FPE_FLTDIV ... FPE_FLTSUB 3 ... 8 ->
  // 1 ... 6
  case SIGFPE: {
    static const int Map[9] = {0, 7, 8, 1, 2, 3, 4, 5, 6};
    f.code = EXIT_OTHER_EXCEPTION;
    f.sig = 8;
    f.sigCode = code >= 1 && code <= 8 ? Map[code] : 0;
    break;
  }

  case SIGTRAP:
    f.code = EXIT_OTHER_EXCEPTION;
    f.sig = 5;
    f.sigCode = 1;
    break;
  }

  return f;
}

Cpu::Context NativeCpu::contextSave() {
  SavedContext *c = new SavedContext{channel().regs, 0};

  if (!started) {
    // the start state: slot 0 of the helper, which it takes before the program
    // starts
    return c;
  }

  size_t s = 1;

  while (s < slotUsed.size() && slotUsed[s])
    s++;

  if (s >= CONTEXT_SLOTS) {
    delete c;
    throw Fail(EXIT_INTERNAL, "too many thread contexts");
  }

  if (s >= slotUsed.size())
    slotUsed.resize(s + 1);

  slotUsed[s] = true;
  c->slot = (int)s;
  ops.push_back({CTX_SAVE, s, 0, 0, -1, false, nullptr, false});
  return c;
}

void NativeCpu::contextRestore(Context ctx) {
  SavedContext *c = static_cast<SavedContext *>(ctx);
  channel().regs = c->regs;
  ops.push_back(
      {CTX_RESTORE, (uint64_t)c->slot, 0, 0, -1, false, nullptr, false});
}

void NativeCpu::contextFree(Context ctx) {
  SavedContext *c = static_cast<SavedContext *>(ctx);

  if (c->slot > 0)
    slotUsed[c->slot] = false;

  delete c;
}

int NativeCpu::slotOf(Reg r) const {
  switch (r) {
  case Reg::PC:
    return slots->pc;
  case Reg::LR:
    return slots->lr;
  case Reg::SP:
    return slots->sp;
  case Reg::FP:
    return slots->fp;
  case Reg::NUMBER:
    return slots->num;
  case Reg::ARG0:
  case Reg::ARG1:
  case Reg::ARG2:
  case Reg::ARG3:
  case Reg::ARG4:
  case Reg::ARG5:
    return slots->a[(int)r - (int)Reg::ARG0];
  case Reg::RESULT:
    return slots->ret;
  case Reg::CPSR: // rflags, eflags, or the CPSR of 32-bit ARM behind r15
    return x86 ? 17 : i386 ? 9 : slots->wsize == 4 ? 16 : -1;
  default:
    return -1;
  }
}
} // namespace native
#endif
