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

// UnicornCpu: the registers, the state of a thread and the contexts.
#include "unicorn.h"
#include <cstring>

namespace {

// The i386 thread state of Darwin (Cpu::threadState).
const int I386State[16] = {
    UC_X86_REG_EAX, UC_X86_REG_EBX,    UC_X86_REG_ECX, UC_X86_REG_EDX,
    UC_X86_REG_EDI, UC_X86_REG_ESI,    UC_X86_REG_EBP, UC_X86_REG_ESP,
    UC_X86_REG_SS,  UC_X86_REG_EFLAGS, UC_X86_REG_EIP, UC_X86_REG_CS,
    UC_X86_REG_DS,  UC_X86_REG_ES,     UC_X86_REG_FS,  UC_X86_REG_GS};

// The Unicorn register for a role on each architecture, -1: none.
int arm32Register(Reg r) {
  switch (r) {
  case Reg::PC:
    return UC_ARM_REG_PC;
  case Reg::LR:
    return UC_ARM_REG_LR;
  case Reg::SP:
    return UC_ARM_REG_SP;
  case Reg::FP:
    return UC_ARM_REG_R7;
  case Reg::NUMBER:
    return UC_ARM_REG_R12;
  case Reg::ARG0:
  case Reg::RESULT:
    return UC_ARM_REG_R0;
  case Reg::ARG1:
    return UC_ARM_REG_R1;
  case Reg::ARG2:
    return UC_ARM_REG_R2;
  case Reg::ARG3:
    return UC_ARM_REG_R3;
  case Reg::CPSR:
    return UC_ARM_REG_CPSR;
  default:
    return -1;
  }
}

int x64Register(Reg r) {
  switch (r) {
  case Reg::PC:
    return UC_X86_REG_RIP;
  case Reg::LR:
  case Reg::SP:
    return UC_X86_REG_RSP;
  case Reg::FP:
    return UC_X86_REG_RBP;
  case Reg::NUMBER:
  case Reg::RESULT:
    return UC_X86_REG_RAX;
  case Reg::ARG0:
    return UC_X86_REG_RDI;
  case Reg::ARG1:
    return UC_X86_REG_RSI;
  case Reg::ARG2:
    return UC_X86_REG_RDX;
  case Reg::ARG3:
    return UC_X86_REG_R10;
  case Reg::ARG4:
    return UC_X86_REG_R8;
  case Reg::ARG5:
    return UC_X86_REG_R9;
  case Reg::CPSR:
    return UC_X86_REG_EFLAGS;
  default:
    return -1;
  }
}

// those of macho-runtime/syscalls/sys-i386.S
int i386Register(Reg r) {
  switch (r) {
  case Reg::PC:
    return UC_X86_REG_EIP;
  case Reg::LR:
  case Reg::SP:
    return UC_X86_REG_ESP;
  case Reg::FP:
    return UC_X86_REG_EBP;
  case Reg::NUMBER:
  case Reg::RESULT:
    return UC_X86_REG_EAX;
  case Reg::ARG0:
    return UC_X86_REG_ECX;
  case Reg::ARG1:
    return UC_X86_REG_EDX;
  case Reg::ARG2:
    return UC_X86_REG_EBX;
  case Reg::ARG3:
    return UC_X86_REG_ESI;
  case Reg::ARG4:
    return UC_X86_REG_EDI;
  case Reg::ARG5:
    return UC_X86_REG_EBP;
  case Reg::CPSR:
    return UC_X86_REG_EFLAGS;
  default:
    return -1;
  }
}

int arm64Register(Reg r) {
  switch (r) {
  case Reg::PC:
    return UC_ARM64_REG_PC;
  case Reg::LR:
    return UC_ARM64_REG_LR;
  case Reg::SP:
    return UC_ARM64_REG_SP;
  case Reg::FP:
    return UC_ARM64_REG_X29;
  case Reg::NUMBER:
    return UC_ARM64_REG_X16;
  case Reg::ARG0:
  case Reg::RESULT:
    return UC_ARM64_REG_X0;
  case Reg::ARG1:
    return UC_ARM64_REG_X1;
  case Reg::ARG2:
    return UC_ARM64_REG_X2;
  case Reg::ARG3:
    return UC_ARM64_REG_X3;
  case Reg::ARG4:
    return UC_ARM64_REG_X4;
  case Reg::ARG5:
    return UC_ARM64_REG_X5;
  default:
    return -1;
  }
}

} // namespace

uint64_t UnicornCpu::reg(Reg r) {
  uint64_t v = 0;
  ucf->reg_read(uc, ucReg(r), &v);

  if (r == Reg::PC && arch == ARCH_ARM32) {
    uint32_t cpsr = 0;
    ucf->reg_read(uc, UC_ARM_REG_CPSR, &cpsr);
    v |= cpsr >> 5 & 1;
  }

  return v;
}

void UnicornCpu::setReg(Reg r, uint64_t v) {
  if (r == Reg::PC && arch == ARCH_ARM32) {
    // Writing the PC register resets the Thumb state in Unicorn, so write the
    // PC first and the CPSR after it.
    uint64_t pc = v & ~1ull;
    ucf->reg_write(uc, ucReg(r), &pc);
    uint32_t cpsr = 0;
    ucf->reg_read(uc, UC_ARM_REG_CPSR, &cpsr);
    // ARM or Thumb state, no IT block
    cpsr = (cpsr & ~0x0600fc20u) | (uint32_t)(v & 1) << 5;
    ucf->reg_write(uc, UC_ARM_REG_CPSR, &cpsr);
    return;
  }

  ucf->reg_write(uc, ucReg(r), &v);
}

bool UnicornCpu::setThreadPointer(uint64_t base) {
  // The base of the segment, which contextSave and contextRestore carry with
  // the thread. UC_X86_REG_GS_BASE is for 64-bit mode only; the MSR
  // (IA32_GS_BASE) sets the base in 32-bit mode too. %gs itself stays 0:
  // Unicorn adds the base without checking the selector.
  if (arch == ARCH_X86_64)
    return ucf->reg_write(uc, UC_X86_REG_GS_BASE, &base) == UC_ERR_OK;

  if (arch != ARCH_I386)
    return false;

  uc_x86_msr msr = {0xc0000101, base};
  return ucf->reg_write(uc, UC_X86_REG_MSR, &msr) == UC_ERR_OK;
}

void UnicornCpu::initState() {
  // VFP and NEON for ARM32 (CPACR, FPEXC), SSE for i386, nothing for x86_64
  switch (arch) {
  case ARCH_X86_64:
    break;
  case ARCH_I386: {
    // Unicorn's 32-bit mode starts with SSE disabled (#UD). Enable it as an
    // OS does: CR0.EM clear, CR0.MP set, and OSFXSR (bit 9) and OSXMMEXCPT
    // (bit 10) in CR4. Every Intel Mac has SSE3.
    uint64_t v = 0;
    ucf->reg_read(uc, UC_X86_REG_CR0, &v);
    v = (v & ~4ull) | 2;
    ucf->reg_write(uc, UC_X86_REG_CR0, &v);
    v = 0;
    ucf->reg_read(uc, UC_X86_REG_CR4, &v);
    v |= 3 << 9;
    ucf->reg_write(uc, UC_X86_REG_CR4, &v);
    break;
  }
  case ARCH_ARM32: {
    uint32_t v = 0;
    ucf->reg_read(uc, UC_ARM_REG_C1_C0_2, &v);
    v |= 0xf << 20;
    ucf->reg_write(uc, UC_ARM_REG_C1_C0_2, &v);
    v = 0x40000000;
    ucf->reg_write(uc, UC_ARM_REG_FPEXC, &v);
    break;
  }

  default: {
    uint64_t v = 3 << 20; // FP and SIMD: CPACR_EL1 FPEN, full access
    ucf->reg_write(uc, UC_ARM64_REG_CPACR_EL1, &v);
  }
  }
}

std::vector<uint64_t> UnicornCpu::threadState() {
  std::vector<uint64_t> v;

  if (arch == ARCH_X86_64) {
    static const int X64Registers[] = {
        UC_X86_REG_RAX, UC_X86_REG_RBX,    UC_X86_REG_RCX, UC_X86_REG_RDX,
        UC_X86_REG_RDI, UC_X86_REG_RSI,    UC_X86_REG_RBP, UC_X86_REG_RSP,
        UC_X86_REG_R8,  UC_X86_REG_R9,     UC_X86_REG_R10, UC_X86_REG_R11,
        UC_X86_REG_R12, UC_X86_REG_R13,    UC_X86_REG_R14, UC_X86_REG_R15,
        UC_X86_REG_RIP, UC_X86_REG_RFLAGS, UC_X86_REG_CS,  UC_X86_REG_FS,
        UC_X86_REG_GS};
    for (int id : X64Registers) {
      uint64_t x = 0;
      ucf->reg_read(uc, id, &x);
      v.push_back(id == UC_X86_REG_CS || id == UC_X86_REG_FS ||
                          id == UC_X86_REG_GS
                      ? x & 0xffff
                      : x);
    }
  } else if (arch == ARCH_I386) {
    for (int id : I386State) {
      uint32_t x = 0;
      ucf->reg_read(uc, id, &x);
      v.push_back(x);
    }
  } else if (arch == ARCH_ARM32) {
    for (int i = 0; i < 17; i++) {
      uint32_t x = 0;
      ucf->reg_read(uc,
                    i < 13    ? UC_ARM_REG_R0 + i
                    : i == 13 ? UC_ARM_REG_SP
                    : i == 14 ? UC_ARM_REG_LR
                    : i == 15 ? UC_ARM_REG_PC
                              : UC_ARM_REG_CPSR,
                    &x);
      v.push_back(x);
    }
  } else {
    for (int i = 0; i < 34; i++) {
      uint64_t x = 0;
      ucf->reg_read(uc,
                    i < 29    ? UC_ARM64_REG_X0 + i
                    : i == 29 ? UC_ARM64_REG_X29
                    : i == 30 ? UC_ARM64_REG_X30
                    : i == 31 ? UC_ARM64_REG_SP
                    : i == 32 ? UC_ARM64_REG_PC
                              : UC_ARM64_REG_NZCV,
                    &x);
      v.push_back(x);
    }
  }

  return v;
}

void UnicornCpu::setThreadState(const std::vector<uint64_t> &v) {
  if (arch == ARCH_X86_64) {
    static const int X64Registers[] = {
        UC_X86_REG_RAX, UC_X86_REG_RBX,   UC_X86_REG_RCX, UC_X86_REG_RDX,
        UC_X86_REG_RDI, UC_X86_REG_RSI,   UC_X86_REG_RBP, UC_X86_REG_RSP,
        UC_X86_REG_R8,  UC_X86_REG_R9,    UC_X86_REG_R10, UC_X86_REG_R11,
        UC_X86_REG_R12, UC_X86_REG_R13,   UC_X86_REG_R14, UC_X86_REG_R15,
        UC_X86_REG_RIP, UC_X86_REG_RFLAGS};
    for (size_t i = 0;
         i < sizeof X64Registers / sizeof X64Registers[0] && i < v.size(); i++)
      ucf->reg_write(uc, X64Registers[i], &v[i]);
  } else if (arch == ARCH_I386) {
    // Not the segment registers: %gs holds the thread data of the runtime.
    for (int i = 0; i < 11 && i < (int)v.size(); i++) {
      uint32_t x = (uint32_t)v[i];

      if (i != 8) // ss
        ucf->reg_write(uc, I386State[i], &x);
    }
  } else if (arch == ARCH_ARM32) {
    for (int i = 0; i < 15 && i < (int)v.size(); i++) {
      uint32_t x = (uint32_t)v[i];
      ucf->reg_write(uc,
                     i < 13    ? UC_ARM_REG_R0 + i
                     : i == 13 ? UC_ARM_REG_SP
                               : UC_ARM_REG_LR,
                     &x);
    }

    // The PC first: writing it resets the Thumb state, which the CPSR then
    // sets.
    uint32_t pc = (uint32_t)v[15] & ~1u, cpsr = (uint32_t)v[16];
    ucf->reg_write(uc, UC_ARM_REG_PC, &pc);
    ucf->reg_write(uc, UC_ARM_REG_CPSR, &cpsr);
  } else {
    for (int i = 0; i < 34 && i < (int)v.size(); i++) {
      ucf->reg_write(uc,
                     i < 29    ? UC_ARM64_REG_X0 + i
                     : i == 29 ? UC_ARM64_REG_X29
                     : i == 30 ? UC_ARM64_REG_X30
                     : i == 31 ? UC_ARM64_REG_SP
                     : i == 32 ? UC_ARM64_REG_PC
                               : UC_ARM64_REG_NZCV,
                     &v[i]);
    }
  }
}

UnicornCpu::Context UnicornCpu::contextSave() {
  uc_context *c = nullptr;

  if (ucf->context_alloc(uc, &c) != UC_ERR_OK ||
      ucf->context_save(uc, c) != UC_ERR_OK) {
    throw Fail(EXIT_INTERNAL, "internal error: contextSave");
  }

  return c;
}

void UnicornCpu::contextRestore(Context c) {
  ucf->context_restore(uc, (uc_context *)c);
}

void UnicornCpu::contextFree(Context c) { ucf->context_free((uc_context *)c); }

int UnicornCpu::ucReg(Reg r) {
  const int id = arch == ARCH_ARM32    ? arm32Register(r)
                 : arch == ARCH_X86_64 ? x64Register(r)
                 : arch == ARCH_I386   ? i386Register(r)
                                       : arm64Register(r);

  if (id < 0)
    throw Fail(EXIT_INTERNAL, "internal error: register not available");

  return id;
}
