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

// The callbacks of translated code: the interface that dynarmic calls, with its
// names.
#include "dynarmic.h"
#include <cstring>

namespace dynarmic {
// Green threads: the loader looks for signals, the time limit and the end of a
// time slice after this many instructions at the latest: linked blocks count
// instructions, but do not see HaltExecution.
const uint64_t MaxSlice = 1 << 20;

// The program does ACCESS to BAD, which is not allowed. The current run ends,
// with the pc at the instruction.
void DynarmicCpu::raise(uint64_t bad, Access access) {
  Thread &t = self();

  if (t.fault)
    return;

  static const char *const Unmapped[] = {
      "read from unmapped memory", "write to unmapped memory",
      "instruction fetch from unmapped memory"};
  static const char *const Denied[] = {
      "read from protected memory", "write to read-only memory",
      "instruction fetch from non-executable memory"};
  static const int Codes[] = {EXIT_READ_FAULT, EXIT_WRITE_FAULT,
                              EXIT_FETCH_FAULT};
  const auto it = find(bad);
  const bool mapped = it != regions.end();
  const int need = access == READ    ? MEM_R | MEM_W
                   : access == WRITE ? MEM_W
                                     : MEM_X;

  // The signals of xnu: SIGSEGV (SEGV_MAPERR), SIGBUS (BUS_ADRERR).
  Fault &f = t.fault.emplace();
  f.code = mapped ? EXIT_PROT_FAULT : Codes[access - 1];
  f.text = !mapped                  ? Unmapped[access - 1]
           : it->second.prot & need ? "access to a mapped file behind its end"
                                    : Denied[access - 1];
  f.sig = mapped ? 10 : 11;
  f.sigCode = mapped ? 2 : 1;
  f.addr = bad;
  f.access = access;
  t.jit().HaltExecution(HaltReason::MemoryAbort);
}

// dynarmic may access the second register of a pair first. The CPU reports the
// first address that is not allowed.
void DynarmicCpu::firstOfPair(Fault &f) {
  Thread &t = self();
  A64::Jit &jit = t.jit();
  uint32_t insn;

  // ldp, stp, ldnp, stnp of general or vector registers
  if (f.access == FETCH || f.code == EXIT_ALIGN_FAULT ||
      !read(jit.GetPC(), &insn, 4) || (insn >> 25 & 0x1d) != 0x14) {
    return;
  }

  const bool vector = insn >> 26 & 1, post = (insn >> 23 & 3) == 1;
  const uint32_t opc = insn >> 30;
  const int size = vector ? 4 << opc : opc == 2 ? 8 : 4;
  const int64_t offset = (int64_t)((int32_t)(insn << 10) >> 25) * size;
  const uint64_t addr =
      jit.GetRegister(insn >> 5 & 31) + (post ? 0 : (uint64_t)offset);
  uint64_t bad;

  if (!allowed(addr, 2 * (uint64_t)size,
               f.access == WRITE ? MEM_W : MEM_R | MEM_W, &bad) &&
      bad != f.addr) {
    t.fault.reset();
    raise(bad, (Access)f.access);
    jit.ClearHalt(HaltReason::MemoryAbort);
    f = *t.fault;
    t.fault.reset();
  }
}

// The first byte of ADDR..ADDR+N that a mapped file does not have.
uint64_t DynarmicCpu::lostByte(uint64_t addr, uint64_t n) {
  const uint64_t next = (addr | (PageSize - 1)) + 1;
  return fileHasPage(addr) && next < addr + n ? next : addr;
}

// The instruction at ADDR. The caller has a Reading.
std::optional<uint32_t> DynarmicCpu::readCode(uint64_t addr) {
  uint32_t insn;

  if (addr % 4 || !allowed(addr, 4, MEM_X))
    return std::nullopt;

  const Region &r = find(addr)->second;

  if (r.prot & (MEM_R | MEM_W) && !r.shared) {
    memcpy(&insn, base + addr, 4);
  } else if (r.prot & (MEM_R | MEM_W)) {
    if (!access(addr, &insn, false))
      return std::nullopt;
  } else if (real ? !forced(addr, &insn, 4, false) : !read(addr, &insn, 4)) {
    return std::nullopt;
  }

  return insn;
}

std::optional<uint32_t> DynarmicCpu::MemoryReadCode(uint64_t addr) {
  Reading lock(*this);
  const std::optional<uint32_t> insn = readCode(addr);

  if (!insn)
    return std::nullopt;

  if (real && isAtomicPair(addr, *insn))
    return 0; // undefined: dynarmic calls InterpreterFallback

  return pointersChecked ? ptrauth::withoutHint(*insn) : *insn;
}

uint8_t DynarmicCpu::MemoryRead8(uint64_t a) { return load<uint8_t>(a); }

uint16_t DynarmicCpu::MemoryRead16(uint64_t a) { return load<uint16_t>(a); }

uint32_t DynarmicCpu::MemoryRead32(uint64_t a) { return load<uint32_t>(a); }

uint64_t DynarmicCpu::MemoryRead64(uint64_t a) { return load<uint64_t>(a); }

A64::Vector DynarmicCpu::MemoryRead128(uint64_t a) {
  return load<A64::Vector>(a);
}

void DynarmicCpu::MemoryWrite8(uint64_t a, uint8_t v) { store(a, v); }

void DynarmicCpu::MemoryWrite16(uint64_t a, uint16_t v) { store(a, v); }

void DynarmicCpu::MemoryWrite32(uint64_t a, uint32_t v) { store(a, v); }

void DynarmicCpu::MemoryWrite64(uint64_t a, uint64_t v) { store(a, v); }

void DynarmicCpu::MemoryWrite128(uint64_t a, A64::Vector v) { store(a, v); }

// The exception numbers of Machine::interrupt. With real threads the thread
// leaves the translated code first: other threads may change it while this one
// handles the call.
void DynarmicCpu::interrupt(int number) {
  if (real) {
    Thread &t = self();
    t.trap = number == 2   ? Stop::CALL
             : number == 7 ? Stop::BREAKPOINT
                           : Stop::UNDEFINED;
    t.jit().HaltExecution(HaltReason::UserDefined1);
    return;
  }

  try {
    handler->interrupt(number);
  } catch (Fail &e) {
    pending.reset(new Fail(e));
    stop();
  }
}

void DynarmicCpu::CallSVC(uint32_t) { interrupt(2); }

void DynarmicCpu::ExceptionRaised(uint64_t pc, A64::Exception e) {
  A64::Jit &jit = self().jit();
  jit.SetPC(pc); // dynarmic has set the next one

  if (e == A64::Exception::NoExecuteFault) {
    if (pointersChecked)
      jit.SetPC(pc = ptrauth::faultAddress(pc));

    Reading lock(*this);
    const uint64_t low = (uint32_t)pc;

    // arm64_32: Clang loads 4 byte constants with an 8 byte ldr and jumps to
    // the result, and the CPU takes 32-bit addresses. The run goes on at the
    // low half if that is mapped, as UnicornCpu::onFetchHigh.
    if (ilp32 && pc != low && low && allowed(low, 4, 0)) {
      jit.SetPC(low);
      return;
    }

    raise(pc, FETCH);
  } else {
    interrupt(e == A64::Exception::Breakpoint ? 7 : 1);
  }
}

// An undefined instruction, or one that dynarmic does not implement: it does
// not tell them apart.
void DynarmicCpu::InterpreterFallback(uint64_t pc, size_t) {
  self().jit().SetPC(pc);

  if ((pointersChecked && authenticate(pc)) || (real && atomicPair(pc)))
    return;

  interrupt(1);
}

// Runs the instruction of pointer authentication at PC. False if it is another
// one.
bool DynarmicCpu::authenticate(uint64_t pc) {
  A64::Jit &jit = self().jit();
  const std::optional<uint32_t> code = MemoryReadCode(pc);

  if (!code)
    return false;

  const uint32_t insn = *code, n = insn >> 5 & 31, d = insn & 31;

  // pacia ... autdb, and with bit 13 the modifier zero
  if ((insn & 0xffffc000) == 0xdac10000) {
    const bool zero = insn >> 13 & 1;
    const auto key = (ptrauth::Key)(insn >> 10 & 3);

    if (zero && n != 31)
      return false;

    const uint64_t modifier = zero ? 0 : regOrSp(n), v = regOrZero(d);
    setRegOrZero(d, insn >> 12 & 1 ? ptrauth::authenticate(v, modifier, key)
                                   : ptrauth::sign(v, modifier, key));
    jit.SetPC(pc + 4);
    return true;
  }

  if ((insn & 0xff200400) == 0xf8200400) { // ldraa, ldrab
    const auto key = insn >> 23 & 1 ? ptrauth::DB : ptrauth::DA;
    const int64_t offset =
        ((int64_t)(insn >> 22 & 1) * -512 + (insn >> 12 & 511)) * 8;
    const uint64_t address =
        ptrauth::authenticate(regOrSp(n), 0, key) + (uint64_t)offset;
    const uint64_t v = load<uint64_t>(address);

    if (self().fault)
      return true;

    if (insn >> 11 & 1) { // pre-index
      if (n == 31)
        jit.SetSP(address);
      else
        jit.SetRegister(n, address);
    }

    setRegOrZero(d, v);
    jit.SetPC(pc + 4);
    return true;
  }

  const bool ret = (insn & 0xfffffbff) == 0xd65f0bff, zero = !(insn >> 24 & 1);

  // braa, blraa and the forms without a modifier (braaz: bit 24 is clear, and
  // Rm is 31), retaa
  if (!ret && ((insn & 0xfedff800) != 0xd61f0800 || (zero && d != 31)))
    return false;

  const uint64_t modifier = ret ? jit.GetSP() : zero ? 0 : regOrSp(d);
  const uint64_t target =
      ptrauth::authenticate(ret ? jit.GetRegister(30) : regOrZero(n), modifier,
                            insn >> 10 & 1 ? ptrauth::IB : ptrauth::IA);

  if (!ret && insn >> 21 & 1) // blr
    jit.SetRegister(30, pc + 4);

  jit.SetPC(target);
  return true;
}

void DynarmicCpu::InstructionCacheOperationRaised(
    A64::InstructionCacheOperation op, uint64_t addr) {
  if (op == A64::InstructionCacheOperation::InvalidateByVAToPoU)
    codeChanged(addr & ~63ull, 64);
  else
    codeChanged(0, ArenaSize);
}

void DynarmicCpu::AddTicks(uint64_t n) {
  instructionsLeft -= std::min(instructionsLeft, n);
}

uint64_t DynarmicCpu::GetTicksRemaining() {
  return std::min(instructionsLeft, MaxSlice);
}

uint64_t DynarmicCpu::GetCNTPCT() {
  return (uint64_t)((unsigned __int128)nowNs() * 24 / 1000);
}
} // namespace dynarmic
