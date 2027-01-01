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

// UnicornCpu: the hooks of Unicorn that are not those of the debugger.
#include "unicorn.h"
#include "alignment.h"

bool UnicornCpu::setHook(uc_hook &h, bool on, int type, void *fn) {
  if (on == (h != 0))
    return false;

  if (on) {
    ucf->hook_add(uc, &h, type, fn, this, 1, 0);
  } else {
    ucf->hook_del(uc, h);
    h = 0;
  }

  return true;
}

void UnicornCpu::onBlock(uc_engine *u, uint64_t, uint32_t, void *user) {
  UnicornCpu *c = (UnicornCpu *)user;

  if (c->kicked.load(std::memory_order_relaxed)) {
    c->kicked = false;
    ucf->emu_stop(u);
  }
}

void UnicornCpu::onCount(uc_engine *u, uint64_t address, uint32_t, void *user) {
  UnicornCpu *c = (UnicornCpu *)user;
  onBlock(u, address, 0, user);

  if (++c->counted > c->budget && (address < c->keepLo || address >= c->keepHi))
    ucf->emu_stop(u);
}

void UnicornCpu::onIntr(uc_engine *u, uint32_t intno, void *user) {
  UnicornCpu *c = (UnicornCpu *)user;

  try {
    c->handler->interrupt((int)intno);
  } catch (Fail &e) {
    c->pending.reset(new Fail(e));
    ucf->emu_stop(u);
  }
}

void UnicornCpu::onMem64(uc_engine *u, uc_mem_type, uint64_t address, int,
                         int64_t, void *user) {
  UnicornCpu *c = (UnicornCpu *)user;

  if ((address & 15) == 0)
    return;

  uint64_t pc = c->reg(Reg::PC);
  uint32_t insn;

  if (!c->read(pc, &insn, 4))
    return;

  int need = needsAlignment64(insn);
  if (need && (address & (need - 1))) {
    c->pending.reset(
        new Fail(EXIT_ALIGN_FAULT,
                 fmt("unaligned access to 0x%llx, pc=0x%llx lr=0x%llx",
                     (unsigned long long)address, (unsigned long long)pc,
                     (unsigned long long)c->reg(Reg::LR))));
    ucf->emu_stop(u);
  }
}

void UnicornCpu::onSyscall(uc_engine *u, void *user) {
  UnicornCpu *c = (UnicornCpu *)user;

  try {
    c->handler->syscallInsn();
  } catch (Fail &e) {
    c->pending.reset(new Fail(e));
    ucf->emu_stop(u);
  }
}

bool UnicornCpu::onFetchHigh(uc_engine *u, uc_mem_type, uint64_t address, int,
                             int64_t, void *user) {
  UnicornCpu *c = (UnicornCpu *)user;
  uint64_t low = address & 0xffffffffull;

  if ((address >> 32) && low) {
    uint32_t t;

    if (!c->read(low, &t, 4))
      return false;

    c->restart = low;
  }

  return false;
}

bool UnicornCpu::endsWideInstruction(uint64_t addr) {
  uint16_t h;
  int n = 0;

  while (n < 64 && addr >= 2 && read(addr -= 2, &h, 2) && h >= 0xe800)
    n++;

  return n & 1;
}

bool UnicornCpu::onInvalidInsn(uc_engine *, void *user) {
  UnicornCpu *c = (UnicornCpu *)user;
  uint64_t pc = c->reg(Reg::PC);
  uint64_t addr = pc & ~1ull;

  // the halfword at addr - 2 seems to end a 32-bit instruction
  bool secondHalf = false;

  // Thumb, hint 1 (YIELD) or 2 (WFE): 1011 1111 <hint> 0000, or the 32-bit
  // form f3af 800<hint>
  if (pc & 1) {
    uint16_t h, first;

    if (addr < 2 || !c->read(addr - 2, &h, 2))
      return false;

    if (h == 0x8001 || h == 0x8002) {
      if (addr < 4 || !c->read(addr - 4, &first, 2) || first != 0xf3af)
        return false;
    } else if (h == 0xbf10 || h == 0xbf20) {
      secondHalf = c->endsWideInstruction(addr - 2);
    } else {
      return false;
    }
  } else {
    // ARM, any condition: cccc 0011 0010 0000 1111 0000 0000 000x, x 1
    // (YIELD) or 2 (WFE)
    uint32_t w, base;

    if (addr < 4 || !c->read(addr - 4, &w, 4) ||
        ((base = w & 0x0fffffffu) != 0x0320f001u && base != 0x0320f002u)) {
      return false;
    }
  }

  if (addr == c->hintCheck)
    return false;

  // A doubtful hint is checked at once.
  if (c->budget > HintResumes ||
      (!secondHalf && ++c->hintResumes < HintResumes)) {
    return true;
  }

  c->hintCheck = addr;
  return false;
}

void UnicornCpu::onMem32(uc_engine *u, uc_mem_type, uint64_t address, int,
                         int64_t, void *user) {
  UnicornCpu *c = (UnicornCpu *)user;

  if ((address & 31) == 0)
    return;

  uint32_t pc, cpsr;
  ucf->reg_read(u, UC_ARM_REG_PC, &pc);
  ucf->reg_read(u, UC_ARM_REG_CPSR, &cpsr);
  uint8_t b[4];

  if (!c->read(pc, b, 4))
    return;

  int hint, rn = 0;
  int need = needsAlignment32(b, cpsr & 0x20, hint, rn);
  uint32_t lr;
  ucf->reg_read(u, UC_ARM_REG_LR, &lr);

  if (hint) {
    uint32_t base;

    if (rn < 13)
      ucf->reg_read(u, UC_ARM_REG_R0 + rn, &base);
    else if (rn == 13)
      ucf->reg_read(u, UC_ARM_REG_SP, &base);
    else if (rn == 14)
      base = lr;
    else
      base = pc;

    if (base & (hint - 1)) {
      c->pending.reset(new Fail(EXIT_ALIGN_FAULT,
                                fmt("alignment hint of %d bytes, base register "
                                    "r%d = 0x%08x, pc=0x%08x lr=0x%08x",
                                    hint, rn, base, pc, lr)));
      ucf->emu_stop(u);
    }

    return;
  }

  if (need && (address & (need - 1))) {
    c->pending.reset(new Fail(
        EXIT_ALIGN_FAULT, fmt("unaligned access to 0x%08x, pc=0x%08x lr=0x%08x",
                              (unsigned)address, pc, lr)));
    ucf->emu_stop(u);
  }
}

// Before it calls a memory hook, Unicorn writes the IT bits of the instruction
// into the CPSR, and the translated code does not clear them when the IT block
// ends in it: the instructions behind the block would be skipped. Translated
// code does not read them there, and writes them itself when it ends inside an
// IT block.
void UnicornCpu::onMem32Done(uc_engine *u, uc_mem_type, uint64_t, int, int64_t,
                             void *user) {
  // CPSR.IT[1:0] and IT[7:2]
  const uint32_t itBits = 0x0600fc00;
  uint32_t cpsr = 0;

  if (((UnicornCpu *)user)->pending)
    return;

  ucf->reg_read(u, UC_ARM_REG_CPSR, &cpsr);

  if (cpsr & itBits) {
    cpsr &= ~itBits;
    ucf->reg_write(u, UC_ARM_REG_CPSR, &cpsr);
  }
}

bool UnicornCpu::onInvalid(uc_engine *, uc_mem_type type, uint64_t address,
                           int size, int64_t value, void *user) {
  UnicornCpu *c = (UnicornCpu *)user;
  const uint64_t n = size > 0 ? (uint64_t)size : 1;

  if ((type == UC_MEM_READ_UNMAPPED || type == UC_MEM_WRITE_UNMAPPED ||
       type == UC_MEM_FETCH_UNMAPPED) &&
      c->touch(address, n)) {
    // Unicorn can go on, but it may still use the entry of its TLB for the
    // unmapped page: a read returns 0 then, a write is lost, and changes of
    // code go unnoticed. After a write it finishes the block even when this
    // function returns false, so that a restart is not possible: the write is
    // done here too.
    if (type == UC_MEM_WRITE_UNMAPPED) {
      auto it = c->rangeAt(address);

      if (it->second.prot & MEM_W && n <= sizeof value &&
          address + n <= it->second.end) {
        uint8_t *p = it->second.p + (address - it->first);

        if (!it->second.file)
          memcpy(p, &value, n);
        else
          c->copyFile(address, p, &value, n, true);
      }

      return true;
    }

    // The run ends before the instruction and starts again there.
    c->restart = c->reg(Reg::PC);
    return false;
  }

  c->badAddr = address;
  c->badPc = c->reg(Reg::PC);
  return false;
}

void UnicornCpu::addHooks() {
  uc_hook h;
  ucf->hook_add(uc, &h, UC_HOOK_INTR, (void *)onIntr, this, 1, 0);
  ucf->hook_add(uc, &h, UC_HOOK_MEM_INVALID, (void *)onInvalid, this, 1, 0);

  if (arch == ARCH_X86_64) {
    ucf->hook_add(uc, &h, UC_HOOK_INSN, (void *)onSyscall, this, 1, 0,
                  UC_X86_INS_SYSCALL);
  }

  if (arch == ARCH_ARM64_32) {
    ucf->hook_add(uc, &h, UC_HOOK_MEM_FETCH_UNMAPPED, (void *)onFetchHigh, this,
                  1, 0);
  }

  if (arch == ARCH_ARM32) {
    ucf->hook_add(uc, &h, UC_HOOK_INSN_INVALID, (void *)onInvalidInsn, this, 1,
                  0);
  }

  if (opts.checkAlign && (arch == ARCH_ARM64 || arch == ARCH_ARM64_32)) {
    ucf->hook_add(uc, &h, UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE, (void *)onMem64,
                  this, 1, 0);
  } else if (opts.checkAlign && arch == ARCH_ARM32) {
    ucf->hook_add(uc, &h, UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE, (void *)onMem32,
                  this, 1, 0);
    ucf->hook_add(uc, &h, UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE,
                  (void *)onMem32Done, this, 1, 0);
  }
}
