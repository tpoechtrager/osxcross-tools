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

#include "lse-minmax.h"
#include <algorithm>
#include <cstring>
#include <vector>

namespace {

// size 111 0 00 A R 1 Rs 0 10o 00 Rn Rt, with a size of 8, 16 or 32 bits; o
// selects LDSMIN.
bool isSignedMinMax(uint32_t insn) {
  return (insn & 0x3f20ec00) == 0x38204000 && insn >> 30 != 3;
}

int64_t signExtend(uint64_t v, unsigned bytes) {
  const uint64_t sign = 1ull << (8 * bytes - 1);
  return (int64_t)(((v & (2 * sign - 1)) ^ sign) - sign);
}

int xReg(unsigned n) {
  return n == 29   ? UC_ARM64_REG_X29
         : n == 30 ? UC_ARM64_REG_X30
                   : UC_ARM64_REG_X0 + (int)n;
}

} // namespace

void SignedMinMaxFix::scan(uint64_t addr, uint64_t size) {
  // Larger ranges are reservations, not code.
  if (size >= 1ull << 32)
    return;

  const uint64_t end = addr + size;
  std::vector<uint32_t> words(16384);
  bool added = false;

  for (uint64_t a = addr & ~3ull; a < end;) {
    const size_t n =
        (size_t)std::min<uint64_t>(words.size() * 4, (end - a + 3) & ~3ull);

    if (!mem.read(a, words.data(), n))
      break;

    for (size_t i = 0; i < n / 4; i++) {
      const uint64_t site = a + 4 * i;
      uc_hook h;

      // The range of the hook includes the next instruction, before which the
      // result is written.
      if (isSignedMinMax(words[i]) && !sites.count(site) &&
          ucf.hook_add(uc, &h, UC_HOOK_CODE, (void *)onCode, this, site,
                       site + 4) == UC_ERR_OK) {
        sites.insert(site);
        ucf.ctl(uc, UC_CTL_WRITE(UC_CTL_TB_REMOVE_CACHE, 2), site, site + 8);
        added = true;
      }
    }

    a += n;
  }

  // removing translations fills the TLB without a check of the permission
  if (added)
    ucf.ctl(uc, UC_CTL_WRITE(UC_CTL_TLB_FLUSH, 0));
}

void SignedMinMaxFix::onCode(uc_engine *, uint64_t address, uint32_t,
                             void *user) {
  SignedMinMaxFix *f = (SignedMinMaxFix *)user;

  if (f->pending.on && address == f->pending.pc + 4)
    f->apply();

  if (f->sites.count(address))
    f->begin(address);
}

// The instruction at PC is about to run: keep what it should leave in memory.
// It still does everything else itself: the faults, and the old value in Rt.
void SignedMinMaxFix::begin(uint64_t pc) {
  uint32_t insn;
  pending.on = false;

  // The code may have changed since scan().
  if (!mem.read(pc, &insn, 4) || !isSignedMinMax(insn))
    return;

  const unsigned rn = insn >> 5 & 31, rs = insn >> 16 & 31,
                 bytes = 1u << (insn >> 30);
  uint64_t addr = 0, operand = 0, old = 0;
  ucf.reg_read(uc, rn == 31 ? UC_ARM64_REG_SP : xReg(rn), &addr);

  if (rs != 31)
    ucf.reg_read(uc, xReg(rs), &operand);

  if (!mem.read(addr, &old, bytes))
    return; // the instruction faults

  const int64_t a = signExtend(old, bytes), b = signExtend(operand, bytes);
  const bool isMin = insn >> 12 & 1;
  pending = {true, pc, addr,
             (uint64_t)(isMin ? std::min(a, b) : std::max(a, b)), bytes};
}

void SignedMinMaxFix::apply() {
  pending.on = false;
  // the host is little-endian, as the program
  mem.write(pending.addr, &pending.value, pending.bytes);
}

void SignedMinMaxFix::finish(bool ok, uint64_t pc) {
  if (pending.on && ok && pc != pending.pc)
    apply();

  pending.on = false;
}
