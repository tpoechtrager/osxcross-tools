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

#ifndef OSXCROSS_MACHO_RUN_CPU_UNICORN_LSE_MINMAX_H
#define OSXCROSS_MACHO_RUN_CPU_UNICORN_LSE_MINMAX_H

// The signed maximum and minimum of LSE (LDSMAX, LDSMIN) with 8, 16 and 32
// bits, which Unicorn 2.1.4 compares as unsigned values: it extends the value
// in memory and the operand with zeros. A hook at each of these instructions
// writes the right result into memory after Unicorn has run it.

#include "unicorn-api.h"
#include "cpu/memory.h"
#include <set>

class SignedMinMaxFix {
public:
  // MEM reads the memory of UC, an AArch64 engine.
  SignedMinMaxFix(const UcApi &ucf, uc_engine *uc, Memory &mem)
      : ucf(ucf), uc(uc), mem(mem) {}

  SignedMinMaxFix(const SignedMinMaxFix &) = delete;
  SignedMinMaxFix &operator=(const SignedMinMaxFix &) = delete;

  // Hooks the instructions in [ADDR, ADDR + SIZE), which holds code.
  void scan(uint64_t addr, uint64_t size);

  // The run has ended at PC, with a fault unless OK. An instruction that ran
  // last gets its result here.
  void finish(bool ok, uint64_t pc);

private:
  static void onCode(uc_engine *u, uint64_t address, uint32_t size, void *user);
  void begin(uint64_t pc);
  void apply();

  const UcApi &ucf;
  uc_engine *uc;
  Memory &mem;
  std::set<uint64_t> sites; // the hooked instructions

  // The instruction that is running, with the result that memory has to have
  // after it.
  struct {
    bool on;
    uint64_t pc, addr, value;
    unsigned bytes;
  } pending = {};
};

#endif // OSXCROSS_MACHO_RUN_CPU_UNICORN_LSE_MINMAX_H
