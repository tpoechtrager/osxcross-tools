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

// The system calls on memory, one method each (memory-calls.h).
#include "core/machine.h"
#include "guest/call-numbers.h"
#include "guest/darwin-errors.h"
#include "syscalls/memory/address-space.h"
#include "syscalls/memory/map-flags.h"
#include "syscalls/memory/memory-calls.h"
#include <algorithm>
#include <sys/mman.h>
#include <unistd.h>
#include <vector>

namespace {
// <sys/mman.h> of Darwin.
enum SyncFlag : uint64_t {
  DARWIN_MS_ASYNC = 0x1,
  DARWIN_MS_SYNC = 0x10,
  DARWIN_MS_ALL = 0x1f
};
enum { DARWIN_PAGEOUT = 10, DARWIN_ZERO = 11 }; // madvise
enum { DARWIN_INHERIT_NONE = 2 }; // minherit: share 0, copy 1, none 2
} // namespace

// An unaligned address is EINVAL, as in Darwin's kernel, with the page size of
// the program (16 KB on arm64 and arm64_32), and so is a range that wraps.
bool MemoryCalls::badRange(uint64_t addr, uint64_t len) const {
  const uint64_t page = machine.arch().page, size = roundup(len, page);
  return addr % page || size < len || addr + size < addr;
}

// mmap(block): addr, len, prot, flags, fd, offset as 64-bit words
int64_t MemoryCalls::mmapBlock(uint64_t block) {
  int64_t b[6];
  machine.mem().mustRead(block, b, sizeof b);
  return space.map(b[0], b[1], (int)b[2], (int)b[3], (int)b[4], b[5], false);
}

// munmap(addr, len): what is not mapped is skipped
int64_t MemoryCalls::munmap(uint64_t addr, uint64_t len) {
  const uint64_t page = machine.arch().page;
  const uint64_t size = roundup(len, page);

  if (badRange(addr, len) || size == 0)
    return -darwin::INVALID_ARGUMENT;

  space.unmapRange(addr, addr + size);
  return 0;
}

// mprotect(addr, len, prot): W^X is not enforced, as for a process without
// the hardened runtime
int64_t MemoryCalls::mprotect(uint64_t addr, uint64_t len, uint64_t prot) {
  Memory &m = machine.mem();
  const uint64_t page = machine.arch().page;
  const uint64_t size = roundup(len, page);

  if (badRange(addr, len)) {
    return -darwin::INVALID_ARGUMENT;
  } else if ((prot & MEM_W) && space.fileMapped(addr, addr + size, true)) {
    // MAP_SHARED of a file that was opened read-only
    return -darwin::PERMISSION_DENIED;
  } else if (!size || m.protect(addr, size, (int)(prot & MEM_ALL))) {
    if (size && (prot & MEM_X))
      m.codeAdded(addr, size);

    return 0;
  } else {
    return -darwin::NO_MEMORY;
  }
}

// msync(addr, len, flags): the host writes the pages of shared file mappings
// back
int64_t MemoryCalls::msync(uint64_t addr, uint64_t len, uint64_t flags) {
  Memory &m = machine.mem();
  const uint64_t page = machine.arch().page;
  const uint64_t size = roundup(len, page);

  if (badRange(addr, len) || (flags & ~(uint64_t)DARWIN_MS_ALL) ||
      (flags & (DARWIN_MS_ASYNC | DARWIN_MS_SYNC)) ==
          (DARWIN_MS_ASYNC | DARWIN_MS_SYNC)) {
    return -darwin::INVALID_ARGUMENT;
  }

  if (!m.covered(addr, size))
    return -darwin::NO_MEMORY;

  space.sync(addr, addr + size, flags & DARWIN_MS_ASYNC);

  return 0;
}

// mincore(addr, len, vec): pages that are not mapped read as 0x80. It fails as
// on Darwin when the end of the pages is beyond the address space (EINVAL) or
// the list does not fit into the memory at 'vec' (EFAULT).
int64_t MemoryCalls::mincore(uint64_t addr, uint64_t len, uint64_t vecAddress) {
  Memory &m = machine.mem();
  const uint64_t page = machine.arch().page;
  uint64_t first = addr - addr % page;

  if (len == 0)
    return 0;

  const uint64_t limit = machine.arch().reg64 ? UINT64_MAX : UINT32_MAX;

  if (len > limit - addr || addr + len > limit - (page - 1))
    return -darwin::INVALID_ARGUMENT;

  // in pieces: the length can be far more than the memory of the program
  const uint64_t pages = (roundup(addr + len, page) - first) / page;
  std::vector<uint8_t> vec((size_t)std::min<uint64_t>(pages, 4096));

  for (uint64_t done = 0; done < pages;) {
    const size_t n = (size_t)std::min<uint64_t>(pages - done, vec.size());

    for (size_t i = 0; i < n; i++)
      vec[i] = incoreByte(first + (done + i) * page);

    if (!m.store(vecAddress + done, vec.data(), n))
      return -darwin::BAD_ADDRESS;

    done += n;
  }

  return 0;
}

uint8_t MemoryCalls::incoreByte(uint64_t p) {
  Memory &m = machine.mem();
  const uint64_t page = machine.arch().page;
#ifdef __OpenBSD__
  uint8_t *h = nullptr; // no mincore()
#else
  uint8_t *h = m.hostPtr(p, page, false);
#endif

  // Unicorn keeps the memory to itself: a page with a non-zero byte counts
  // as resident.
  if (!h) {
    std::vector<uint8_t> pg(page);

    if (m.read(p, pg.data(), pg.size())) {
      for (uint8_t c : pg)
        if (c)
          return space.fileMapped(p, p + page, false) ? 0x03 : 0x87;
    }
  }

#ifndef __OpenBSD__
  // The host pages that hold the page of the program. The page of the
  // program is several host pages on arm64.
  if (h) {
    uintptr_t hp = (uintptr_t)sysconf(_SC_PAGESIZE);
    uintptr_t lo = (uintptr_t)h & ~(hp - 1),
              hi = ((uintptr_t)h + page + hp - 1) & ~(hp - 1);
    std::vector<unsigned char> res((hi - lo) / hp);
#ifdef __linux__
    unsigned char *rv = res.data();
#else
    char *rv = (char *)res.data();
#endif
    if (::mincore((void *)lo, hi - lo, rv) == 0) {
      bool resident = false;

      for (unsigned char c : res)
        resident |= (c & 1) != 0;

      if (resident)
        return space.fileMapped(p, p + page, false) ? 0x03 : 0x87;
    }
  }
#endif

  return 0x80;
}

// mlock, munlock(addr, len): the address is rounded down; nothing is locked
// minherit(addr, len, inherit): accepted, fork copies all memory
int64_t MemoryCalls::checkOnly(uint64_t num, uint64_t addr, uint64_t len,
                               uint64_t inherit) {
  Memory &m = machine.mem();
  const uint64_t page = machine.arch().page;
  uint64_t a = addr - addr % page, e = roundup(addr + len, page);

  if (e < a || (num == guest::Call::MINHERIT && inherit > DARWIN_INHERIT_NONE))
    return -darwin::INVALID_ARGUMENT;
  else if (!m.covered(a, e - a))
    return num == guest::Call::MINHERIT ? -darwin::INVALID_ARGUMENT
                                        : -darwin::NO_MEMORY;
  else
    return 0;
}

// madvise(addr, len, advice) as on macOS 26: the pages keep their contents,
// also for MADV_DONTNEED, MADV_FREE and MADV_FREE_REUSABLE; MADV_ZERO zeroes
// them. The address is rounded down to a page.
int64_t MemoryCalls::madvise(uint64_t addr, uint64_t len, uint64_t adviceArg) {
  Memory &m = machine.mem();
  const uint64_t page = machine.arch().page;
  uint64_t a = addr & ~(page - 1), e = roundup(addr + len, page);
  int advice = (int)adviceArg;

  if (advice == DARWIN_PAGEOUT)
    return -darwin::NOT_SUPPORTED;
  else if (advice < 0 || advice > DARWIN_ZERO)
    return -darwin::INVALID_ARGUMENT;
  else if (len == 0)
    return 0;
  else if (addr + len < addr || e < a || !m.covered(a, e - a))
    return -darwin::INVALID_ARGUMENT;
  else if (advice != DARWIN_ZERO)
    return 0;
  else if (space.fileMapped(a, e, false))
    return -darwin::NOT_PERMITTED;
  else
    return m.discard(a, e - a) ? 0 : -darwin::INVALID_ARGUMENT;
}

// mrun_discard(addr, len): the heap gives free pages back; they read zeros.
// The pages of a shared file mapping are skipped.
int64_t MemoryCalls::discard(uint64_t addr, uint64_t len) {
  Memory &m = machine.mem();
  const uint64_t page = machine.arch().page;
  const uint64_t size = roundup(len, page);

  if (badRange(addr, len) || !m.covered(addr, size))
    return -darwin::INVALID_ARGUMENT;

  if (!space.fileMapped(addr, addr + size, false)) {
    m.discard(addr, size);
  } else {
    for (uint64_t p = addr; p < addr + size; p += page)
      if (!space.fileMapped(p, p + page, false))
        m.discard(p, page);
  }

  return 0;
}

// sys_icache_invalidate(addr, len): code that the program wrote. With
// --native the helper has flushed the instruction cache (flush_code in
// native-runner/traps.c).
int64_t MemoryCalls::flushCode(uint64_t addr, uint64_t len) {
  Memory &m = machine.mem();
  m.codeChanged(addr, len);
  m.codeAdded(addr, len);
  return 0;
}

// vm_allocate(&addr, size): anywhere, the address is returned in *addr
int64_t MemoryCalls::vmAllocate(uint64_t addressOut, uint64_t size) {
  const uint64_t page = machine.arch().page;
  uint64_t addr;

  if (!space.allocate(roundup(size, page), addr))
    return darwin::MACH_NO_SPACE;

  machine.mem().writeWord(addressOut, addr, machine.arch().ws);
  return darwin::MACH_SUCCESS;
}

// vm_deallocate(addr, size): also memory of mmap, as on Darwin; pages that
// are not mapped are skipped
int64_t MemoryCalls::vmDeallocate(uint64_t addr, uint64_t len) {
  const uint64_t page = machine.arch().page;
  space.unmapRange(addr - addr % page, roundup(addr + len, page));
  return darwin::MACH_SUCCESS;
}

// vm_remap(block): block = target, size, src, flags; returns cur and max
// after them
int64_t MemoryCalls::vmRemap(uint64_t block) {
  Memory &m = machine.mem();
  const uint64_t page = machine.arch().page;
  const int ws = machine.arch().ws;
  uint64_t target = m.readWord(block, ws), size = m.readWord(block + ws, ws),
           src = m.readWord(block + 2 * ws, ws),
           flags = m.readWord(block + 3 * ws, ws);
  const uint64_t vmFlagsOverwrite = 0x4000;
  bool overwrite = flags == vmFlagsOverwrite;

  // only a fixed address: no VM_FLAGS_ANYWHERE
  if ((flags && !overwrite) || target % page || src % page || size % page)
    return darwin::MACH_INVALID_ARGUMENT;

  if (!space.remap(target, size, src, overwrite))
    return darwin::MACH_NO_SPACE;

  m.writeWord(block + 4 * ws, MEM_R | MEM_X, ws);
  m.writeWord(block + 5 * ws, MEM_ALL, ws);
  return darwin::MACH_SUCCESS;
}

// Call::VM_QUERY(what, addr, block). WHAT 0: the first region that ends above
// ADDR; the block gets its start, end and protection (three 64-bit words);
// returns 0, or -1 when there is none. WHAT 1: the block gets the lowest mapped
// address and the end of the address space (task_info TASK_VM_INFO min_address
// and max_address).
int64_t MemoryCalls::vmQuery(uint64_t what, uint64_t addr, uint64_t block) {
  Memory &m = machine.mem();
  uint64_t s = 0, e = 0;
  int prot = 0;

  if (what == 0) {
    if (!space.vmRegion(addr, &s, &e, &prot))
      return -1;

    uint64_t b[3] = {s, e, (uint64_t)prot};
    m.mustWrite(block, b, sizeof b);
    return 0;
  }

  if (what == 1) {
    uint64_t b[2] = {space.vmRegion(machine.arch().page, &s, &e, &prot) ? s : 0,
                     space.addressLimit()};
    m.mustWrite(block, b, sizeof b);
    return 0;
  }

  return -1;
}

int64_t MemoryCalls::serve(uint64_t num, uint64_t arg0, uint64_t arg1,
                           uint64_t arg2) {
  switch (num) {
  case guest::Call::MMAP: // the older runtimes: anonymous, -1 for an error
  // the same below 4 GB (64-bit programs: thread stacks)
  case guest::Call::MMAP_LOW: {
    const int64_t a = space.map(arg0, arg1, (int)arg2,
                                (int)(machine.reg(Reg::ARG3) | DARWIN_MAP_ANON),
                                -1, 0, num == guest::Call::MMAP_LOW);
    return a < 0 ? -1 : a;
  }

  case guest::Call::MMAP_BLOCK:
    return mmapBlock(arg0);
  case guest::Call::MUNMAP:
    return munmap(arg0, arg1);
  case guest::Call::MPROTECT:
    return mprotect(arg0, arg1, arg2);
  case guest::Call::MSYNC:
    return msync(arg0, arg1, arg2);
  case guest::Call::MINCORE:
    return mincore(arg0, arg1, arg2);
  case guest::Call::MLOCK:
  case guest::Call::MUNLOCK:
  case guest::Call::MINHERIT:
    return checkOnly(num, arg0, arg1, arg2);
  case guest::Call::MADVISE:
    return madvise(arg0, arg1, arg2);
  case guest::Call::DISCARD:
    return discard(arg0, arg1);
  case guest::Call::VM_QUERY:
    return vmQuery(arg0, arg1, arg2);
  case guest::Call::CACHE_FLUSH:
    return flushCode(arg0, arg1);
  case guest::Call::VM_ALLOCATE:
    return vmAllocate(arg0, arg1);
  case guest::Call::VM_DEALLOCATE:
    return vmDeallocate(arg0, arg1);
  case guest::Call::VM_REMAP:
    return vmRemap(arg0);
  }

  throw Fail(EXIT_BAD_SYSCALL,
             fmt("unknown system call %llu at %s", (unsigned long long)num,
                 machine.where().c_str()));
}
