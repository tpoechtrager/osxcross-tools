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
#include "debugger/gdb-protocol.h"
#include "debugger/gdb-stub.h"
#include <algorithm>

using namespace gdbproto;

void GdbStub::addReg(const std::string &name, int bits, const char *type,
                     const char *generic, int dwarf, int eh, int feature) {
  regs.push_back({name, bits, type, generic, dwarf, eh, feature});
}

// The registers in the order of GDB's standard target descriptions
// (features/aarch64-core.xml, arm-core.xml, i386/64bit-core.xml, 64bit-sse.xml,
// 32bit-core.xml, 32bit-sse.xml), so that GDB accepts them. LLDB takes the
// DWARF and eh_frame numbers and the generic roles from the attributes.
void GdbStub::setupRegs() {
  const ArchInfo &ai = m.arch();

  if (ai.a64)
    setupRegsArm64();
  else if (ai.kind == ARCH_ARM32)
    setupRegsArm();
  else if (ai.kind == ARCH_X86_64)
    setupRegsX64();
  else
    setupRegsI386();
}

void GdbStub::setupRegsArm64() {
  features = {"org.gnu.gdb.aarch64.core", "org.gnu.gdb.aarch64.fpu"};

  for (int i = 0; i < 31; i++) {
    addReg("x" + std::to_string(i), 64, "int",
           i == 29   ? "fp"
           : i == 30 ? "ra"
                     : nullptr,
           i, i, 0);
  }

  addReg("sp", 64, "data_ptr", "sp", 31, 31, 0);
  addReg("pc", 64, "code_ptr", "pc", 32, 32, 0);
  addReg("cpsr", 32, "int", "flags", 33, 33, 0);

  for (int i = 0; i < 32; i++)
    addReg("v" + std::to_string(i), 128, "uint128", nullptr, 64 + i, 64 + i, 1);

  addReg("fpsr", 32, "int", nullptr, -1, -1, 1);
  addReg("fpcr", 32, "int", nullptr, -1, -1, 1);
}

void GdbStub::setupRegsArm() {
  features = {"org.gnu.gdb.arm.core", "org.gnu.gdb.arm.vfp"};

  for (int i = 0; i < 13; i++) { // Darwin's frame pointer is r7
    addReg("r" + std::to_string(i), 32, "int", i == 7 ? "fp" : nullptr, i, i,
           0);
  }

  addReg("sp", 32, "data_ptr", "sp", 13, 13, 0);
  addReg("lr", 32, "int", "ra", 14, 14, 0);
  addReg("pc", 32, "code_ptr", "pc", 15, 15, 0);
  addReg("cpsr", 32, "int", "flags", -1, -1, 0);

  for (int i = 0; i < 32; i++) {
    addReg("d" + std::to_string(i), 64, "ieee_double", nullptr, 256 + i,
           256 + i, 1);
  }

  addReg("fpscr", 32, "int", nullptr, -1, -1, 1);
}

void GdbStub::setupRegsX64() {
  features = {"org.gnu.gdb.i386.core", "org.gnu.gdb.i386.sse"};
  static const struct {
    const char *n;
    int dwarf;
    const char *gen;
  } Core[] = {{"rax", 0, nullptr}, {"rbx", 3, nullptr}, {"rcx", 2, nullptr},
              {"rdx", 1, nullptr}, {"rsi", 4, nullptr}, {"rdi", 5, nullptr},
              {"rbp", 6, "fp"},    {"rsp", 7, "sp"}};

  for (auto &r : Core) {
    addReg(r.n, 64, r.dwarf == 7 ? "data_ptr" : "int", r.gen, r.dwarf, r.dwarf,
           0);
  }

  for (int i = 8; i < 16; i++)
    addReg("r" + std::to_string(i), 64, "int", nullptr, i, i, 0);

  addReg("rip", 64, "code_ptr", "pc", 16, 16, 0);
  addReg("eflags", 32, "int", "flags", 49, 49, 0);
  static const char *segs[] = {"cs", "ss", "ds", "es", "fs", "gs"};
  static const int SegDwarf[] = {51, 52, 53, 50, 54, 55};

  for (int i = 0; i < 6; i++)
    addReg(segs[i], 32, "int", nullptr, SegDwarf[i], SegDwarf[i], 0);

  for (int i = 0; i < 8; i++)
    addReg("st" + std::to_string(i), 80, "i387_ext", nullptr, 33 + i, 33 + i,
           0);

  for (const char *n :
       {"fctrl", "fstat", "ftag", "fiseg", "fioff", "foseg", "fooff", "fop"}) {
    addReg(n, 32, "int", nullptr, -1, -1, 0);
  }

  for (int i = 0; i < 16; i++) {
    addReg("xmm" + std::to_string(i), 128, "uint128", nullptr, 17 + i, 17 + i,
           1);
  }

  addReg("mxcsr", 32, "int", nullptr, -1, -1, 1);
}

// eh_frame of Darwin swaps esp and ebp
void GdbStub::setupRegsI386() {
  features = {"org.gnu.gdb.i386.core", "org.gnu.gdb.i386.sse"};
  static const struct {
    const char *n;
    int dwarf, eh;
    const char *gen;
  } Core[] = {{"eax", 0, 0, nullptr}, {"ecx", 1, 1, nullptr},
              {"edx", 2, 2, nullptr}, {"ebx", 3, 3, nullptr},
              {"esp", 4, 5, "sp"},    {"ebp", 5, 4, "fp"},
              {"esi", 6, 6, nullptr}, {"edi", 7, 7, nullptr},
              {"eip", 8, 8, "pc"},    {"eflags", 9, 9, "flags"}};

  for (auto &r : Core) {
    addReg(r.n, 32,
           r.dwarf == 8   ? "code_ptr"
           : r.dwarf == 4 ? "data_ptr"
                          : "int",
           r.gen, r.dwarf, r.eh, 0);
  }

  for (const char *n : {"cs", "ss", "ds", "es", "fs", "gs"})
    addReg(n, 32, "int", nullptr, -1, -1, 0);

  for (int i = 0; i < 8; i++)
    addReg("st" + std::to_string(i), 80, "i387_ext", nullptr, 11 + i, 12 + i,
           0);

  for (const char *n :
       {"fctrl", "fstat", "ftag", "fiseg", "fioff", "foseg", "fooff", "fop"}) {
    addReg(n, 32, "int", nullptr, -1, -1, 0);
  }

  for (int i = 0; i < 8; i++) {
    addReg("xmm" + std::to_string(i), 128, "uint128", nullptr, 21 + i, 21 + i,
           1);
  }

  addReg("mxcsr", 32, "int", nullptr, -1, -1, 1);
}

std::string GdbStub::targetXml() {
  const ArchInfo &ai = m.arch();
  std::string x = "<?xml version=\"1.0\"?>\n<!DOCTYPE target SYSTEM "
                  "\"gdb-target.dtd\">\n<target version=\"1.0\">\n";
  x += std::string("<architecture>") +
       (ai.a64                   ? "aarch64"
        : ai.kind == ARCH_ARM32  ? "arm"
        : ai.kind == ARCH_X86_64 ? "i386:x86-64"
                                 : "i386") +
       "</architecture>\n";

  for (size_t f = 0; f < features.size(); f++) {
    x += "<feature name=\"" + features[f] + "\">\n";

    for (size_t i = 0; i < regs.size(); i++) {
      const RegDef &r = regs[i];

      if (r.feature != (int)f)
        continue;

      x += fmt("<reg name=\"%s\" bitsize=\"%d\" regnum=\"%zu\" type=\"%s\" "
               "group=\"%s\"",
               r.name.c_str(), r.bits, i, r.type, f == 0 ? "general" : "float");

      if (r.generic)
        x += fmt(" generic=\"%s\"", r.generic);

      if (r.dwarf >= 0)
        x += fmt(" dwarf_regnum=\"%d\" ehframe_regnum=\"%d\"", r.dwarf, r.eh);

      x += "/>\n";
    }

    x += "</feature>\n";
  }

  return x + "</target>\n";
}

bool GdbStub::regIO(uint64_t thread, size_t n, std::vector<uint8_t> &v,
                    bool write) {
  const RegDef &r = regs[n];
  v.resize((size_t)r.bits / 8);
  bool ok = false;

  if (!write)
    std::fill(v.begin(), v.end(), 0);

  bool found = m.scheduler().withThread(thread ? thread : stopThread, [&] {
    ok = m.cpu().debugReg(r.name, v.data(), v.size(), write);
  });

  return found && (ok || !write);
}

std::string GdbStub::readRegs(uint64_t thread) {
  std::string s;

  for (size_t i = 0; i < regs.size(); i++) {
    std::vector<uint8_t> v;
    regIO(thread, i, v, false);
    s += toHex(v.data(), v.size());
  }

  return s;
}

bool GdbStub::writeRegs(uint64_t thread, const std::string &hex) {
  std::vector<uint8_t> all;
  size_t size = 0;

  for (const RegDef &r : regs)
    size += (size_t)r.bits / 8;

  // A packet or a thread that is refused writes nothing.
  if (!fromHex(hex, all) || all.size() != size ||
      !m.scheduler().withThread(thread ? thread : stopThread, [] {}))
    return false;

  size_t off = 0;
  // what to put back after a register that cannot be written
  std::vector<std::pair<size_t, std::vector<uint8_t>>> written;

  for (size_t i = 0; i < regs.size(); i++) {
    size_t n = (size_t)regs[i].bits / 8;
    std::vector<uint8_t> v(all.begin() + off, all.begin() + off + n);
    std::vector<uint8_t> old;
    regIO(thread, i, old, false);

    // Writing a segment register of x86 again resets the base address that
    // belongs to it, so only what changes is written.
    if (v != old) {
      if (!regIO(thread, i, v, true)) {
        for (auto &w : written)
          regIO(thread, w.first, w.second, true);

        return false;
      }

      written.emplace_back(i, old);
    }

    off += n;
  }

  return true;
}
