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

// The system calls on memory: mmap and the like, the vm_ calls of Mach and the
// cache flush. They read the arguments, check them and leave the work on the
// mappings to AddressSpace (address-space.h).

#include <cstdint>

class AddressSpace;
class Machine;

// Syscalls owns the one object. The callers hold the lock of the loader.
//
// Every method that serves a call returns what the program gets. The calls of
// Unix return 0 or -errno of Darwin, the vm_ calls of Mach a kern_return_t.
// None of them sets a register.
class MemoryCalls {
public:
  MemoryCalls(Machine &machine, AddressSpace &space)
      : machine(machine), space(space) {}

  // The call 'num' with its first three arguments. mmap reads the fourth from
  // its register. Throws Fail for a number that is not a call.
  int64_t serve(uint64_t num, uint64_t arg0, uint64_t arg1, uint64_t arg2);

private:
  Machine &machine;
  AddressSpace &space;

  // Whether munmap, mprotect, msync and mrun_discard refuse the range.
  bool badRange(uint64_t addr, uint64_t len) const;

  // ---- mmap and the like ----

  int64_t mmapBlock(uint64_t block);
  int64_t munmap(uint64_t addr, uint64_t len);
  int64_t mprotect(uint64_t addr, uint64_t len, uint64_t prot);
  int64_t msync(uint64_t addr, uint64_t len, uint64_t flags);
  int64_t mincore(uint64_t addr, uint64_t len, uint64_t vecAddress);
  // The byte that mincore gives for the page of the program at 'p'.
  uint8_t incoreByte(uint64_t p);
  // mlock, munlock and minherit ('num'): only the range and the value of
  // minherit are checked.
  int64_t checkOnly(uint64_t num, uint64_t addr, uint64_t len,
                    uint64_t inherit);
  int64_t madvise(uint64_t addr, uint64_t len, uint64_t adviceArg);

  // ---- Calls of the runtime ----

  int64_t discard(uint64_t addr, uint64_t len);
  int64_t flushCode(uint64_t addr, uint64_t len);

  // ---- Mach ----

  int64_t vmAllocate(uint64_t addressOut, uint64_t size);
  int64_t vmDeallocate(uint64_t addr, uint64_t len);
  int64_t vmRemap(uint64_t block);
  int64_t vmQuery(uint64_t what, uint64_t addr, uint64_t block);
};

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_MEMORY_MEMORY_CALLS_H
