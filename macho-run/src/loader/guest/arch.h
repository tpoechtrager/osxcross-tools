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

#include "../../macho-runtime/include/mrun-interface.h"
#include "support/bytes.h"

inline uint64_t roundup(uint64_t x, uint64_t page = 0x1000) {
  return (x + page - 1) & ~(page - 1);
}

// Address space of the guest.
const uint64_t PageSize = 0x1000;
// arm64 page size of Darwin: mmap, vm_allocate, getpagesize
const uint64_t PageSize64 = 0x4000;
const uint64_t StackTop = MRUN_STACK_TOP;
extern uint64_t stackSize; // default 8 MB (Darwin), --stack-mb changes it
// mmap of every guest below 4 GB. 64-bit guests use it only for what must lie
// below 4 GB (the stacks of the threads, see mrun_map_low); their other
// mappings come from Heap64Base to Heap64Limit.
const uint64_t HeapBase = 0x20000000;
const uint64_t HeapLimit = 0x60000000;
// Above the dylibs of a 64-bit program (from 0x300000000) and below the area of
// the native helper (0x4000000000). Untouched pages cost no memory. The lowest
// free address is used first, so the mappings lie below 64 GB as on macOS,
// unless the program needs more than that: AddressSanitizer of an arm64 program
// puts its shadow memory above Reserved64Limit and treats everything below as
// memory of the program.
const uint64_t Heap64Base = 0x400000000ull;
const uint64_t Heap64Limit = 0x3f00000000ull;
// The range that xnu keeps from every arm64 process of macOS
// (MACH_VM_MIN/MAX_GPU_CARVEOUT_ADDRESS of <mach/arm/vm_param.h>). It holds the
// upper part of the mmap area and the native helper here.
const uint64_t Reserved64Base = 0x1000000000ull;
const uint64_t Reserved64Limit = 0x7000000000ull;
// The end of the address space of a 64-bit program for iOS and the other
// devices (MACH_VM_JUMBO_ADDRESS of xnu, see Syscalls::darwinMax), and of the
// mmap area of such a program.
const uint64_t DeviceVmMax = 0xfc0000000ull;
// vm_allocate and vm_remap, up to the stack
const uint64_t VmBase = 0x60000000;
const uint64_t VmLimit = 0x68000000;
// The native mode keeps its helper for 32-bit programs from here up, so they
// cannot map anything there. A 32-bit kernel gives a process 3 GB (ARM: 16 MB
// less). The helper has about 330 MB of stacks and ends below the vdso of such
// a kernel. native-runner/build.sh links it at this address.
const uint64_t Helper32Base = 0xa0000000;
// a page with one clrex instruction (threads: clear the exclusive monitor)
const uint64_t ClrexStub = 0x7fff0000;

inline bool inHeap(uint64_t a) {
  return (HeapBase <= a && a < HeapLimit) ||
         (Heap64Base <= a && a < Heap64Limit);
}

enum ArchKind { ARCH_ARM32, ARCH_ARM64, ARCH_ARM64_32, ARCH_X86_64, ARCH_I386 };

struct ArchInfo {
  ArchKind kind;
  const char *name;
  bool wide; // 8 byte pointers (arm64, x86_64)
  bool a64;  // AArch64 code (arm64, arm64_32)
  bool x86;
  bool reg64;    // 64 bit registers
  int ws;        // size of a pointer, vm_address_t and size_t of the guest
  uint64_t page; // page size of the guest for mmap, vm_allocate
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

struct CpuModel {
  const char *name;
  ArchKind kind;

  // Only used when readImage needs a 32-bit ARM fallback slice.
  ArmSubtype subtype = ARM_V7;
};

const CpuModel *findCpuModel(const std::string &name);

#endif // OSXCROSS_MACHO_RUN_GUEST_ARCH_H
