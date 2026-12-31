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

#include "ptrauth.h"
#include <algorithm>

namespace {

// op0, op1, CRn, CRm, op2 and the value of a system register.
struct SystemRegister {
  uint32_t op0, op1, crn, crm, op2;
  uint64_t value;
};

// EnIA, EnIB, EnDA, EnDB
const uint64_t SctlrKeys = 1ull << 31 | 1ull << 30 | 1ull << 27 | 1ull << 13;
const uint64_t HcrApiApk = 3ull << 40;
// and RW, RES1, NS: HCR_EL2 counts only there
const uint64_t ScrApiApkNs = 3ull << 16 | 1ull << 10 | 0x30 | 1;

// T0SZ for addresses of 47 bits. As on Darwin, the top byte of a data address
// is ignored (TBI0), and that of a code address is not (TBID0) and belongs to
// the signature.
const uint64_t TcrDarwin = (64 - PtrauthAddressBits) | 1ull << 37 | 1ull << 51;

// The keys are constants: a signature stays valid in the child of a fork, and
// every run gives the same values.
const SystemRegister SystemRegisters[] = {
    // APIAKey
    {3, 0, 2, 1, 0, 0x243f6a8885a308d3ull},
    {3, 0, 2, 1, 1, 0x13198a2e03707344ull},
    // APIBKey
    {3, 0, 2, 1, 2, 0x9216d5d98979fb1bull},
    {3, 0, 2, 1, 3, 0xd1310ba698dfb5acull},
    // APDAKey
    {3, 0, 2, 2, 0, 0x2ffd72dbd01adfb7ull},
    {3, 0, 2, 2, 1, 0xb8e1afed6a267e96ull},
    // APDBKey
    {3, 0, 2, 2, 2, 0xba7c9045f12c7f99ull},
    {3, 0, 2, 2, 3, 0x24a19947b3916cf7ull},
    // APGAKey
    {3, 0, 2, 3, 0, 0x0801f2e2858efc16ull},
    {3, 0, 2, 3, 1, 0x636920d871574e69ull},
    // TCR_EL1
    {3, 0, 2, 0, 2, TcrDarwin},
};

bool access(const UcApi &ucf, uc_engine *uc, const SystemRegister &r,
            uint64_t &value, bool write) {
  uc_arm64_cp_reg c = {r.crn, r.crm, r.op0, r.op1, r.op2, value};

  if (write)
    return ucf.reg_write(uc, UC_ARM64_REG_CP_REG, &c) == UC_ERR_OK;

  bool ok = ucf.reg_read(uc, UC_ARM64_REG_CP_REG, &c) == UC_ERR_OK;
  value = c.val;
  return ok;
}

bool addBits(const UcApi &ucf, uc_engine *uc, const SystemRegister &r) {
  uint64_t v = 0;

  if (!access(ucf, uc, r, v, false))
    return false;

  v |= r.value;
  return access(ucf, uc, r, v, true);
}

// For each key: sign the entries (value, modifier) from x0 to x1. The entries
// are 16 bytes long.
const uint64_t CodeAddress = 0x10000, DataAddress = 0x100000;
const size_t Entries = 4096, Loop = 5;
// pacia, pacib, pacda, pacdb x2, x3
const uint32_t PacInstructions[] = {0xdac10062, 0xdac10462, 0xdac10862,
                                    0xdac10c62};

} // namespace

bool setUpPtrauth(const UcApi &ucf, uc_engine *uc) {
  // Without the bits of HCR_EL2 and SCR_EL3 the instructions trap to an
  // exception level that does not exist here.
  bool ok = addBits(ucf, uc, {3, 4, 1, 1, 0, HcrApiApk}) &&
            addBits(ucf, uc, {3, 6, 1, 1, 0, ScrApiApkNs});

  for (auto &r : SystemRegisters) {
    uint64_t v = r.value;
    ok = ok && access(ucf, uc, r, v, true);
  }

  // Last: without the enable bits the instructions do nothing, so the program
  // can run unchecked after a failure.
  return ok && addBits(ucf, uc, {3, 0, 1, 0, 0, SctlrKeys});
}

PointerSigner::~PointerSigner() {
  if (uc)
    ucf.close(uc);
}

bool PointerSigner::start() {
  if (ucf.open(UC_ARCH_ARM64, UC_MODE_ARM, &uc) != UC_ERR_OK) {
    uc = nullptr;
    return false;
  }

  std::vector<uint32_t> code;

  for (uint32_t pac : PacInstructions) {
    const uint32_t loop[Loop] = {
        0xa9400c02, // ldp x2, x3, [x0]
        pac,
        0xf8010402, // str x2, [x0], #16
        0xeb01001f, // cmp x0, x1
        0x54ffff81, // b.ne to the ldp
    };
    code.insert(code.end(), loop, loop + Loop);
  }

  if (ucf.ctl(uc, UC_CTL_WRITE(UC_CTL_CPU_MODEL, 1), UC_CPU_ARM64_MAX) !=
          UC_ERR_OK ||
      !setUpPtrauth(ucf, uc) ||
      ucf.mem_map(uc, CodeAddress, 0x1000, UC_PROT_ALL) != UC_ERR_OK ||
      ucf.mem_map(uc, DataAddress, Entries * 16, UC_PROT_ALL) != UC_ERR_OK ||
      ucf.mem_write(uc, CodeAddress, code.data(), code.size() * 4) !=
          UC_ERR_OK) {
    return false;
  }

  std::vector<AuthPointer> probe(4, {0, 0x12340, 0, false, 0});

  for (int k = 0; k < 4; k++)
    probe[k].key = k;

  for (uint64_t v : sign(probe))
    if (v == probe[0].value)
      return false;

  return true;
}

std::vector<uint64_t>
PointerSigner::sign(const std::vector<AuthPointer> &pointers) {
  std::vector<uint64_t> out(pointers.size());
  std::vector<size_t> of[4];

  for (size_t i = 0; i < pointers.size(); i++)
    of[pointers[i].key & 3].push_back(i);

  for (int k = 0; k < 4; k++) {
    for (size_t at = 0; at < of[k].size(); at += Entries) {
      const size_t n = std::min(Entries, of[k].size() - at);
      std::vector<uint64_t> entries(2 * n);

      for (size_t i = 0; i < n; i++) {
        const AuthPointer &p = pointers[of[k][at + i]];
        entries[2 * i] = p.value;
        entries[2 * i + 1] =
            p.addressDiversity
                ? (p.addr & 0xffffffffffffull) | (uint64_t)p.diversity << 48
                : p.diversity;
      }

      const uint64_t start = CodeAddress + k * Loop * 4, x0 = DataAddress,
                     x1 = DataAddress + 16 * n;

      if (ucf.mem_write(uc, DataAddress, entries.data(), 16 * n) != UC_ERR_OK ||
          ucf.reg_write(uc, UC_ARM64_REG_X0, &x0) != UC_ERR_OK ||
          ucf.reg_write(uc, UC_ARM64_REG_X1, &x1) != UC_ERR_OK ||
          ucf.emu_start(uc, start, start + Loop * 4, 0, 0) != UC_ERR_OK ||
          ucf.mem_read(uc, DataAddress, entries.data(), 16 * n) != UC_ERR_OK) {
        throw Fail(EXIT_INTERNAL, "internal error: cannot sign pointers");
      }

      for (size_t i = 0; i < n; i++)
        out[of[k][at + i]] = entries[2 * i];
    }
  }

  return out;
}
