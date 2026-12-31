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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_MEMORY_MEMORY_CALLS_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_MEMORY_MEMORY_CALLS_H

#include <cstdint>

class AddressSpace;
class Machine;

class MemoryCalls {
public:
  MemoryCalls(Machine &machine, AddressSpace &space)
      : machine(machine), space(space) {}

  int64_t serve(uint64_t num, uint64_t arg0, uint64_t arg1, uint64_t arg2);

private:
  Machine &machine;
  AddressSpace &space;

  bool badRange(uint64_t addr, uint64_t len) const;
  // mmap(block): the six arguments as 64-bit words
  int64_t mmapBlock(uint64_t block);
  int64_t munmap(uint64_t addr, uint64_t len);
  int64_t mprotect(uint64_t addr, uint64_t len, uint64_t prot);
  int64_t msync(uint64_t addr, uint64_t len, uint64_t flags);
  int64_t mincore(uint64_t addr, uint64_t len, uint64_t vecAddress);
  // the byte that mincore gives for the page at p
  uint8_t incoreByte(uint64_t p);
  // mlock, munlock and minherit: only the range and the value are checked
  int64_t checkOnly(uint64_t num, uint64_t addr, uint64_t len,
                    uint64_t inherit);
  int64_t madvise(uint64_t addr, uint64_t len, uint64_t adviceArg);
  int64_t discard(uint64_t addr, uint64_t len);
  int64_t flushCode(uint64_t addr, uint64_t len);
  int64_t vmAllocate(uint64_t addressOut, uint64_t size);
  int64_t vmDeallocate(uint64_t addr, uint64_t len);
  int64_t vmRemap(uint64_t block);
  int64_t vmQuery(uint64_t what, uint64_t addr, uint64_t block);
};

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_MEMORY_MEMORY_CALLS_H
