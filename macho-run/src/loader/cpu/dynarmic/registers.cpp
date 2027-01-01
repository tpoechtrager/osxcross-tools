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

// The registers and contexts of the threads under dynarmic.
#include "dynarmic.h"

namespace dynarmic {
static size_t number(Reg r) {
  switch (r) {
  case Reg::LR:
    return 30;
  case Reg::FP:
    return 29;
  case Reg::NUMBER:
    return 16;
  case Reg::ARG0:
  case Reg::RESULT:
    return 0;
  case Reg::ARG1:
  case Reg::ARG2:
  case Reg::ARG3:
  case Reg::ARG4:
  case Reg::ARG5:
    return 1 + ((size_t)r - (size_t)Reg::ARG1);
  default:
    throw Fail(EXIT_INTERNAL, "internal error: register not available");
  }
}

uint64_t DynarmicCpu::reg(Reg r) {
  A64::Jit &jit = self().jit();
  return r == Reg::PC   ? jit.GetPC()
         : r == Reg::SP ? jit.GetSP()
                        : jit.GetRegister(number(r));
}

void DynarmicCpu::setReg(Reg r, uint64_t v) {
  A64::Jit &jit = self().jit();

  if (r == Reg::PC)
    jit.SetPC(v);
  else if (r == Reg::SP)
    jit.SetSP(v);
  else
    jit.SetRegister(number(r), v);
}

std::vector<uint64_t> DynarmicCpu::stateOf(const A64::Jit &jit) {
  const auto x = jit.GetRegisters();
  std::vector<uint64_t> v(x.begin(), x.end());

  v.insert(v.end(), {jit.GetSP(), jit.GetPC(), jit.GetPstate() & 0xf0000000});
  return v;
}

void DynarmicCpu::changeState(A64::Jit &jit, const std::vector<uint64_t> &v) {
  for (size_t i = 0; i < v.size() && i < 34; i++)
    if (i < 31)
      jit.SetRegister(i, v[i]);
    else if (i == 31)
      jit.SetSP(v[i]);
    else if (i == 32)
      jit.SetPC(v[i]);
    else
      jit.SetPstate((uint32_t)v[i] & 0xf0000000);
}

Cpu::Context DynarmicCpu::contextSave() {
  Thread &t = self();
  A64::Jit &jit = t.jit();
  return new SavedContext{jit.GetRegisters(), jit.GetVectors(), jit.GetSP(),
                          jit.GetPC(),        t.tpidr,          jit.GetPstate(),
                          jit.GetFpcr(),      jit.GetFpsr()};
}

void DynarmicCpu::contextRestore(Context c) {
  const SavedContext &s = *(const SavedContext *)c;
  Thread &t = self();
  A64::Jit &jit = t.jit();

  jit.SetRegisters(s.x);
  jit.SetVectors(s.v);
  jit.SetSP(s.sp);
  jit.SetPC(s.pc);
  jit.SetPstate(s.pstate);
  jit.SetFpcr(s.fpcr);
  jit.SetFpsr(s.fpsr);
  t.tpidr = s.tpidr;
}

void DynarmicCpu::contextFree(Context c) { delete (SavedContext *)c; }

uint64_t DynarmicCpu::regOrSp(uint32_t number) {
  return number == 31 ? self().jit().GetSP() : self().jit().GetRegister(number);
}

uint64_t DynarmicCpu::regOrZero(uint32_t number) {
  return number == 31 ? 0 : self().jit().GetRegister(number);
}

void DynarmicCpu::setRegOrZero(uint32_t number, uint64_t v) {
  if (number != 31)
    self().jit().SetRegister(number, v);
}
} // namespace dynarmic
