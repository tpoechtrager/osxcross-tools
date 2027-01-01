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

#ifndef OSXCROSS_MACHO_RUN_GUEST_ARCH_H
#define OSXCROSS_MACHO_RUN_GUEST_ARCH_H

// The architectures that the loader runs and the CPU models of --cpu. The
// layout of the address space is in guest/address-space.h.

#include "guest/address-space.h"
#include "support/bytes.h"

enum ArchKind { ARCH_ARM32, ARCH_ARM64, ARCH_ARM64_32, ARCH_X86_64, ARCH_I386 };

// What the loader needs to know about an architecture. The objects are
// constants, one for each ArchKind (archInfo).
struct ArchInfo {
  ArchKind kind;
  const char *name;
  bool wide; // 8 byte pointers (arm64, x86_64)
  bool a64;  // AArch64 code (arm64, arm64_32)
  bool x86;
  bool reg64;    // 64 bit registers
  int ws;        // size of a pointer, vm_address_t and size_t of the program
  uint64_t page; // page size of the program for mmap, vm_allocate
  uint64_t mask; // results go to a register of this width
};

inline const ArchInfo &archInfo(ArchKind k) {
  static const ArchInfo ArchTable[] = {
      {ARCH_ARM32, "armv7", false, false, false, false, 4, PageSize,
       0xffffffffull},
      {ARCH_ARM64, "arm64", true, true, false, true, 8, PageSize64, ~0ull},
      {ARCH_ARM64_32, "arm64_32", false, true, false, true, 4, PageSize64,
       ~0ull},
      {ARCH_X86_64, "x86_64", true, false, true, true, 8, PageSize, ~0ull},
      {ARCH_I386, "i386", false, false, true, false, 4, PageSize,
       0xffffffffull},
  };
  return ArchTable[k];
}

// Mach-O CPU subtypes for 32-bit ARM slices.
enum ArmSubtype { ARM_V6 = 6, ARM_V7 = 9, ARM_V7S = 11, ARM_V7K = 12 };

// A processor that --cpu can name.
struct CpuModel {
  const char *name;
  ArchKind kind;

  // Only used when readImage needs a 32-bit ARM fallback slice.
  ArmSubtype subtype = ARM_V7;
};

// The model with the name NAME, or null.
const CpuModel *findCpuModel(const std::string &name);

#endif // OSXCROSS_MACHO_RUN_GUEST_ARCH_H
