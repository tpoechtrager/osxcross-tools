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

// The address space of the program as the Mach VM calls of Darwin see it
// (mach_vm_region_recurse, the address limits of task_info), and the MAP_FIXED
// mappings outside the areas of mmap that need it: the shadow memory of
// AddressSanitizer reserves terabytes at fixed addresses.
#include "core/machine.h"
#include "support/own-descriptors.h"
#include "syscalls/memory/address-space.h"
#include "syscalls/syscalls.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace {
// MACH_VM_MAX_ADDRESS of a macOS process: x86_64 (task_info on macOS 26) and
// arm64 (<mach/arm/vm_param.h>).
const uint64_t DarwinMaxX86 = 0x7fffffe00000ull;
const uint64_t DarwinMaxArm64 = 0x7ffffe000000ull;

// The end of the user address space of the host: the top of the stack rounded
// up to a power of two (2^47 on x86_64, 2^39 or 2^48 on aarch64, depending on
// the kernel).
uint64_t hostLimit() {
  static uint64_t limit = []() -> uint64_t {
    uint64_t top = 0;
    LoaderFdLimit raised;
    FILE *f = fopen("/proc/self/maps", "re");
    char line[512];

    while (f && fgets(line, sizeof line, f)) {
      unsigned long long s, e;

      if (strstr(line, "[stack]") && sscanf(line, "%llx-%llx", &s, &e) == 2)
        top = e;
    }

    if (f)
      fclose(f);

    if (!top)
      return 1ull << 47;

    uint64_t l = 1;

    while (l < top)
      l <<= 1;

    return l;
  }();

  return limit;
}

} // namespace

// Darwin's end of the address space of a 64-bit program. On iOS and the other
// devices it is not MACH_VM_MAX_ADDRESS of the SDK (8 TB in the iOS 27 SDK) but
// vm_map_max of the process: xnu sets it in pmap_max_64bit_offset
// (osfmk/arm64/sptm/pmap/pmap.c) to 11.375 or 15.375 GB, depending on the
// memory of the device, or to MACH_VM_JUMBO_ADDRESS (63 GB) for a process with
// the extended virtual addressing entitlement. The dylibs and the mmap area of
// the emulator need more than 15 GB, so a program gets the jumbo layout.
// AddressSanitizer then puts its shadow below that end, as on a device without
// the debug memory range (it uses that range only when the end lies above 448
// GB).
uint64_t AddressSpace::darwinMax() {
  const ArchInfo &a = machine.arch();
  return a.x86 ? DarwinMaxX86 : deviceLayout ? DeviceVmMax : DarwinMaxArm64;
}

// The end of the address space that the program can map: 4 GB for 32-bit
// programs; for 64-bit ones the smallest of the limits of the host, the CPU
// runner and Darwin.
uint64_t AddressSpace::addressLimit() {
  return machine.arch().wide
             ? std::min(
                   {hostLimit(), machine.mem().highestAddress(), darwinMax()})
             : 1ull << 32;
}

// The first region that ends above ADDR, in pages of the program: where the
// host has smaller pages (4 KB under a 16 KB arm64 program), the regions that
// share a page of the program are one region. Where the host has less address
// space than Darwin, the part above its limit is one region without access, so
// that a program that sizes its mappings by Darwin's limit does not choose
// addresses there. The free parts of Reserved64Base to Reserved64Limit are
// regions without access for an arm64 program that is not for a device.
bool AddressSpace::vmRegion(uint64_t addr, uint64_t *start, uint64_t *end,
                            int *prot) {
  Memory &m = machine.mem();
  uint64_t limit = addressLimit(), page = machine.arch().page, s, e;
  int p;
  const ArchInfo &a = machine.arch();
  bool found = m.region(addr, start, end, prot) && *start < limit;

  if (a.wide && a.a64 && !deviceLayout) {
    uint64_t next = std::min(found ? *start - *start % page : limit,
                             Reserved64Limit),
             from = Reserved64Base;

    if (addr < next && next > from) {
      // ADDR is in a gap: the region starts where the mapping before it ends.
      while (from <= addr && m.region(from, &s, &e, &p) && s <= addr)
        from = roundup(e, page);

      if (from < next) {
        *start = from;
        *end = next;
        *prot = 0;
        return true;
      }
    }
  }

  if (found) {
    *start -= *start % page;
    *end = std::min(roundup(*end, page), limit);

    while (*end < limit && m.region(*end, &s, &e, &p) && s < *end) {
      *end = std::min(roundup(e, page), limit);
      *prot |= p;
    }

    return true;
  }

  if (a.wide && limit < darwinMax() && addr < darwinMax()) {
    *start = limit;
    *end = darwinMax();
    *prot = 0;
    return true;
  }

  return false;
}

// A MAP_FIXED mapping outside the areas of mmap holds A.
bool AddressSpace::inFar(uint64_t a) const {
  auto it = farMaps.upper_bound(a);

  return it != farMaps.begin() && a < std::prev(it)->second;
}

// [a, e) is below the limit and holds nothing but MAP_FIXED mappings outside
// the areas of mmap and memory of vm_allocate, which a new one replaces, and
// what the runner can remove.
bool AddressSpace::farFree(uint64_t a, uint64_t e) {
  uint64_t s, t, page = machine.arch().page;
  int prot;

  if (e > addressLimit())
    return false;

  for (uint64_t p = a; p < e && machine.mem().region(p, &s, &t, &prot) && s < e;
       p = t) {
    // The part of [s, t) in [a, e) must be covered by farMaps and vmPages.
    for (uint64_t c = std::max(s, a), ce = std::min(t, e); c < ce;)
      if (inFar(c))
        c = std::prev(farMaps.upper_bound(c))->second;
      else if (vmPages.count(c / page))
        c = (c / page + 1) * page;
      else if (machine.mem().vacate(s, t))
        c = ce;
      else
        return false;
  }

  return true;
}

// munmap: the MAP_FIXED mappings outside the areas of mmap in [a, e).
void AddressSpace::releaseFar(uint64_t a, uint64_t e) {
  auto it = farMaps.upper_bound(a);

  if (it != farMaps.begin())
    --it;

  while (it != farMaps.end() && it->first < e) {
    uint64_t s = it->first, t = it->second;

    if (t <= a) {
      ++it;
      continue;
    }

    it = farMaps.erase(it);
    uint64_t cs = std::max(s, a), ce = std::min(t, e);

    if (s < cs)
      farMaps[s] = cs;

    if (ce < t)
      farMaps[ce] = t;

    forgetFileMaps(cs, ce);
    machine.mem().unmap(cs, ce - cs);
  }
}

// Call::VM_QUERY(what, addr, block). WHAT 0: the first region that ends above
// ADDR; the block gets its start, end and protection (three 64-bit words);
// returns 0, or -1 when there is none. WHAT 1: the block gets the lowest mapped
// address and the end of the address space (task_info TASK_VM_INFO min_address
// and max_address).
void Syscalls::sysVmQuery(uint64_t what, uint64_t addr, uint64_t block) {
  Memory &m = machine.mem();
  uint64_t s = 0, e = 0;
  int prot = 0;

  if (what == 0) {
    if (!space.vmRegion(addr, &s, &e, &prot)) {
      machine.setRet((uint64_t)-1);
      return;
    }

    uint64_t b[3] = {s, e, (uint64_t)prot};
    m.mustWrite(block, b, sizeof b);
    machine.setRet(0);
    return;
  }

  if (what == 1) {
    uint64_t b[2] = {space.vmRegion(machine.arch().page, &s, &e, &prot) ? s : 0,
                     space.addressLimit()};
    m.mustWrite(block, b, sizeof b);
    machine.setRet(0);
    return;
  }

  machine.setRet((uint64_t)-1);
}
