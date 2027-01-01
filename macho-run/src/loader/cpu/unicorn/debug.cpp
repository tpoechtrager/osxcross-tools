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

// UnicornCpu: breakpoints, watchpoints and registers for the debugger.
#include "unicorn.h"
#include <cstring>

namespace {

// K for a name R of PREFIX and the number K below COUNT, -1 for other names.
int numberedName(const std::string &r, const char *prefix, int count) {
  size_t l = strlen(prefix);

  if (r.compare(0, l, prefix) != 0 || r.size() == l || r.size() > l + 2)
    return -1;

  int k = 0;

  for (size_t i = l; i < r.size(); i++) {
    if (r[i] < '0' || r[i] > '9')
      return -1;

    k = k * 10 + (r[i] - '0');
  }

  return k < count ? k : -1;
}

// The debugger's register names of each architecture, -1: none.
int arm64DebugRegister(const std::string &r) {
  int k;

  if ((k = numberedName(r, "x", 29)) >= 0)
    return UC_ARM64_REG_X0 + k;

  if ((k = numberedName(r, "v", 32)) >= 0)
    return UC_ARM64_REG_V0 + k;

  static const struct {
    const char *n;
    int id;
  } A64Registers[] = {{"x29", UC_ARM64_REG_X29},   {"x30", UC_ARM64_REG_X30},
                      {"sp", UC_ARM64_REG_SP},     {"pc", UC_ARM64_REG_PC},
                      {"cpsr", UC_ARM64_REG_NZCV}, {"fpsr", UC_ARM64_REG_FPSR},
                      {"fpcr", UC_ARM64_REG_FPCR}};

  for (auto &x : A64Registers)
    if (r == x.n)
      return x.id;

  return -1;
}

int arm32DebugRegister(const std::string &r) {
  int k;

  if ((k = numberedName(r, "r", 13)) >= 0)
    return UC_ARM_REG_R0 + k;

  if ((k = numberedName(r, "d", 32)) >= 0)
    return UC_ARM_REG_D0 + k;

  return r == "sp"      ? UC_ARM_REG_SP
         : r == "lr"    ? UC_ARM_REG_LR
         : r == "pc"    ? UC_ARM_REG_PC
         : r == "cpsr"  ? UC_ARM_REG_CPSR
         : r == "fpscr" ? UC_ARM_REG_FPSCR
                        : -1;
}

int x86DebugRegister(const std::string &r, bool x64) {
  int k;

  if ((k = numberedName(r, "st", 8)) >= 0)
    return UC_X86_REG_ST0 + k;

  if ((k = numberedName(r, "xmm", x64 ? 16 : 8)) >= 0)
    return UC_X86_REG_XMM0 + k;

  if (x64 && (k = numberedName(r, "r", 16)) >= 8)
    return UC_X86_REG_R8 + (k - 8);

  static const struct {
    const char *n;
    int id;
  } Registers64[] = {{"rax", UC_X86_REG_RAX}, {"rbx", UC_X86_REG_RBX},
                     {"rcx", UC_X86_REG_RCX}, {"rdx", UC_X86_REG_RDX},
                     {"rsi", UC_X86_REG_RSI}, {"rdi", UC_X86_REG_RDI},
                     {"rbp", UC_X86_REG_RBP}, {"rsp", UC_X86_REG_RSP},
                     {"rip", UC_X86_REG_RIP}},
    Registers32[] = {{"eax", UC_X86_REG_EAX}, {"ebx", UC_X86_REG_EBX},
                     {"ecx", UC_X86_REG_ECX}, {"edx", UC_X86_REG_EDX},
                     {"esi", UC_X86_REG_ESI}, {"edi", UC_X86_REG_EDI},
                     {"ebp", UC_X86_REG_EBP}, {"esp", UC_X86_REG_ESP},
                     {"eip", UC_X86_REG_EIP}},
    Common[] = {{"eflags", UC_X86_REG_EFLAGS}, {"cs", UC_X86_REG_CS},
                {"ss", UC_X86_REG_SS},         {"ds", UC_X86_REG_DS},
                {"es", UC_X86_REG_ES},         {"fs", UC_X86_REG_FS},
                {"gs", UC_X86_REG_GS},         {"fctrl", UC_X86_REG_FPCW},
                {"fstat", UC_X86_REG_FPSW},    {"ftag", UC_X86_REG_FPTAG},
                {"fiseg", UC_X86_REG_FCS},     {"fioff", UC_X86_REG_FIP},
                {"foseg", UC_X86_REG_FDS},     {"fooff", UC_X86_REG_FDP},
                {"fop", UC_X86_REG_FOP},       {"mxcsr", UC_X86_REG_MXCSR}};

  for (auto &x : x64 ? Registers64 : Registers32)
    if (r == x.n)
      return x.id;

  for (auto &x : Common)
    if (r == x.n)
      return x.id;

  return -1;
}

} // namespace

bool UnicornCpu::setBreakpoint(uint64_t addr, bool on) {
  auto it = bps.find(addr);

  if (on && it == bps.end()) {
    uc_hook h;

    if (ucf->hook_add(uc, &h, UC_HOOK_CODE, (void *)onBreak, this, addr,
                      addr) != UC_ERR_OK) {
      return false;
    }

    bps[addr] = h;
  } else if (!on && it != bps.end()) {
    ucf->hook_del(uc, it->second);
    bps.erase(it);
  } else {
    return true;
  }

  // Code that was translated before keeps running without the hook.
  ucf->ctl(uc, UC_CTL_WRITE(UC_CTL_TB_REMOVE_CACHE, 2), addr, addr + 1);
  return true;
}

void UnicornCpu::skipBreakpointOnce(uint64_t addr) { skipAt = addr; }

bool UnicornCpu::setWatchpoint(uint64_t addr, uint64_t len, int type, bool on) {
  auto key = std::make_tuple(addr, len, type);
  auto it = wps.find(key);

  if (on && it == wps.end()) {
    uc_hook h;
    int t =
        (type & 1 ? UC_HOOK_MEM_WRITE : 0) | (type & 2 ? UC_HOOK_MEM_READ : 0);

    if (!len || ucf->hook_add(uc, &h, t, (void *)onWatch, this, addr,
                              addr + len - 1) != UC_ERR_OK) {
      return false;
    }

    wps[key] = h;
  } else if (!on && it != wps.end()) {
    ucf->hook_del(uc, it->second);
    wps.erase(it);
  }

  return true;
}

bool UnicornCpu::watchpointHit(uint64_t &addr, int &type) {
  addr = watchAddr;
  type = watchType;
  return watchType != 0;
}

uint64_t UnicornCpu::breakpointHit() { return hitAt; }

bool UnicornCpu::debugReg(const std::string &name, void *buf, size_t n,
                          bool write) {
  int id = debugRegId(name);

  if (id < 0 || n > 64)
    return false;

  uint8_t v[64] = {0};

  if (write) {
    memcpy(v, buf, n);

    // Writing the PC of ARM32 resets the Thumb state: keep the CPSR.
    uint32_t cpsr = 0;

    if (arch == ARCH_ARM32 && id == UC_ARM_REG_PC)
      ucf->reg_read(uc, UC_ARM_REG_CPSR, &cpsr);

    bool ok = ucf->reg_write(uc, id, v) == UC_ERR_OK;

    if (arch == ARCH_ARM32 && id == UC_ARM_REG_PC)
      ucf->reg_write(uc, UC_ARM_REG_CPSR, &cpsr);

    return ok;
  }

  if (ucf->reg_read(uc, id, v) != UC_ERR_OK)
    return false;

  memcpy(buf, v, n);
  return true;
}

int UnicornCpu::debugRegId(const std::string &r) {
  if (arch == ARCH_ARM64 || arch == ARCH_ARM64_32)
    return arm64DebugRegister(r);

  if (arch == ARCH_ARM32)
    return arm32DebugRegister(r);

  return x86DebugRegister(r, arch == ARCH_X86_64);
}

void UnicornCpu::onWatch(uc_engine *u, uc_mem_type type, uint64_t address, int,
                         int64_t, void *user) {
  UnicornCpu *c = (UnicornCpu *)user;

  if (!c->watchType && !c->watchMute) {
    c->watchType = type == UC_MEM_WRITE ? 1 : 2;
    c->watchAddr = address;

    // A load can have written a register of its address at the stop.
    if (!c->watchRegs)
      ucf->context_alloc(u, &c->watchRegs);

    if (c->watchRegs)
      ucf->context_save(u, c->watchRegs);

    ucf->emu_stop(u);
  }
}

void UnicornCpu::onBreak(uc_engine *u, uint64_t address, uint32_t, void *user) {
  UnicornCpu *c = (UnicornCpu *)user;

  if (address == c->skipAt) {
    c->skipAt = ~0ull;
    return;
  }

  if (c->hitAt == ~0ull) {
    c->hitAt = address;
    ucf->emu_stop(u);
  }
}
