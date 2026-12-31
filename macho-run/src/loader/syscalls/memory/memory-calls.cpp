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
#include "guest/call-numbers.h"
#include "guest/darwin-errors.h"
#include "syscalls/blocking.h"
#include "syscalls/memory/address-space.h"
#include "syscalls/syscalls.h"
#include <algorithm>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <unistd.h>
#include <vector>

namespace {
// <sys/mman.h> of Darwin.
enum MapFlag : uint64_t {
  DARWIN_MAP_SHARED = 0x1,
  DARWIN_MAP_PRIVATE = 0x2,
  DARWIN_MAP_FIXED = 0x10,
  DARWIN_MAP_ANON = 0x1000
};
enum SyncFlag : uint64_t {
  DARWIN_MS_ASYNC = 0x1,
  DARWIN_MS_SYNC = 0x10,
  DARWIN_MS_ALL = 0x1f
};
enum { DARWIN_PAGEOUT = 10, DARWIN_ZERO = 11 }; // madvise
enum { DARWIN_INHERIT_NONE = 2 }; // minherit: share 0, copy 1, none 2
} // namespace

// mmap(addr, len, prot, flags, fd, off) with the flags of Darwin. Returns the
// address or -errno. LOW: below 4 GB (the thread stacks of 64-bit programs).
int64_t Syscalls::mmapCall(uint64_t addr, uint64_t len, int prot, int flags,
                           int fd, uint64_t off, bool low) {
  Memory &m = machine.mem();
  uint64_t page = machine.arch().page, size = roundup(len, page);
  bool anon = flags & DARWIN_MAP_ANON, shared = flags & DARWIN_MAP_SHARED,
       fixed = flags & DARWIN_MAP_FIXED;

  space.initMaps();

  // The checks of Darwin's mmap: libsyscall refuses a length of 0 and flags
  // without MAP_SHARED or MAP_PRIVATE, the kernel an unaligned offset or
  // MAP_FIXED address.
  if (len == 0 || size < len ||
      !(flags & (DARWIN_MAP_SHARED | DARWIN_MAP_PRIVATE)) ||
      (fixed && addr % page) || (!anon && off % page)) {
    return -darwin::INVALID_ARGUMENT;
  }

  // A 32-bit macho-run cannot hold it, and size_t would keep only the low 32
  // bits.
  if (size != (size_t)size)
    return -darwin::NO_MEMORY;

  prot &= MEM_ALL;
  struct stat st;
  int mode = 0;

  if (!anon) {
    const bool known = space.childFile != AddressSpace::NoChildFile ||
                       descriptors.mayBeUsed(fd);
    fd = space.childFile != AddressSpace::NoChildFile ? space.childFile : fd;

    if (fd < 0 || !known || (mode = fcntl(fd, F_GETFL)) < 0 ||
        fstat(fd, &st) < 0) {
      return -darwin::BAD_DESCRIPTOR;
    }

    mode &= O_ACCMODE;

    if (S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode) || S_ISDIR(st.st_mode))
      return -darwin::INVALID_ARGUMENT;

    if (mode == O_WRONLY || (shared && (prot & MEM_W) && mode != O_RDWR))
      return -darwin::PERMISSION_DENIED;

    if (!S_ISREG(st.st_mode))
      return -darwin::NO_DEVICE;
  }

  AddrRanges *r = machine.arch().wide && !low ? &space.highMap : &space.lowMap;
  auto unmap = [&](uint64_t s, uint64_t n) {
    space.forgetFileMaps(s, s + n);
    m.unmap(s, n);
  };

  // The parts of a MAP_FIXED mapping inside the areas of mmap and outside them.
  // The areas must know their part, or a later mmap gets an address inside the
  // mapping.
  auto parts = [&](auto inside, auto outside) {
    uint64_t a = addr, e = addr + size;

    for (AddrRanges *area : {&space.lowMap, &space.highMap}) {
      uint64_t s = std::max(a, area->begin()), t = std::min(e, area->end());

      if (s < t) {
        if (a < s)
          outside(a, s);

        inside(*area, s, t);
        a = t;
      }
    }

    if (a < e)
      outside(a, e);
  };

  if (fixed) {
    // Inside the areas of mmap, where the loader keeps nothing of its own, or
    // where nothing is mapped (except other such mappings and memory of
    // vm_allocate).
    bool free = addr + size > addr;

    if (free) {
      parts(
          [](AddrRanges &, uint64_t, uint64_t) {},
          [&](uint64_t s, uint64_t t) { free = free && space.farFree(s, t); });
    }

    if (!free)
      return -darwin::NO_MEMORY;

    parts([&](AddrRanges &area, uint64_t s,
              uint64_t t) { area.take(s, t, page, unmap); },
          [&](uint64_t s, uint64_t t) {
            space.releaseFar(s, t);
            space.releaseVm(s, t);
          });
  } else if (!r->alloc(size, page, &addr,
                       anon && r == &space.highMap && size >= HugePage
                           ? HugePage
                           : page)) {
    return -darwin::NO_MEMORY;
  }

  const uint64_t filebytes = !anon && (uint64_t)st.st_size > off
                                 ? std::min<uint64_t>(size, st.st_size - off)
                                 : 0;
  bool ok;

  if (!anon && shared) {
    ok = m.mapHostFile(addr, size, prot, fd, off, mode == O_RDWR);

    if (ok)
      space.fileMaps[addr] = {addr + size, mode == O_RDWR};
  } else if (!anon) {
    ok = space.mapPrivate(addr, size, prot, fd, off, filebytes, st, !fixed);
  } else {
    ok = (shared && m.mapShared(addr, size, prot)) || m.map(addr, size, prot);
  }

  if (ok && !anon && (prot & MEM_X))
    m.codeAdded(addr, filebytes);

  if (ok && fixed) {
    parts([](AddrRanges &, uint64_t, uint64_t) {},
          [&](uint64_t s, uint64_t t) { space.farMaps[s] = t; });
  }

  if (!ok) {
    if (fixed) {
      parts(
          [&](AddrRanges &area, uint64_t s, uint64_t t) {
            area.release(s, t, page, [](uint64_t, uint64_t) {});
          },
          [](uint64_t, uint64_t) {});
    } else {
      r->cancel(addr, size, page);
    }

    return anon || !shared ? -darwin::NO_MEMORY : -darwin::NO_DEVICE;
  }

  return (int64_t)addr;
}

void Syscalls::memoryCall(uint64_t num, uint64_t r0, uint64_t r1, uint64_t r2) {
  Memory &m = machine.mem();
  uint64_t page = machine.arch().page;
  int ws = machine.arch().ws;
  uint64_t size = roundup(r1, page);
  // The range of munmap, mprotect, msync and madvise: an unaligned address is
  // EINVAL, as in Darwin's kernel, with the page size of the program (16 KB on
  // arm64 and arm64_32).
  bool badRange = r0 % page || size < r1 || r0 + size < r0;

  switch (num) {
  case guest::Call::MMAP: // the older runtimes: anonymous, -1 for an error
  // the same below 4 GB (64-bit guests: thread stacks)
  case guest::Call::MMAP_LOW: {
    int64_t a = mmapCall(r0, r1, (int)r2,
                         (int)(machine.reg(Reg::ARG3) | DARWIN_MAP_ANON), -1, 0,
                         num == guest::Call::MMAP_LOW);
    machine.setRet(a < 0 ? (uint64_t)-1 : (uint64_t)a);
    return;
  }

  // mmap(block): addr, len, prot, flags, fd, offset as 64-bit words
  case guest::Call::MMAP_BLOCK: {
    int64_t b[6];
    m.mustRead(r0, b, sizeof b);
    machine.setRet((uint64_t)mmapCall(b[0], b[1], (int)b[2], (int)b[3],
                                      (int)b[4], b[5], false));
    return;
  }

  case guest::Call::MUNMAP: // munmap(addr, len): what is not mapped is skipped
    if (badRange || size == 0) {
      machine.setRet(-darwin::INVALID_ARGUMENT);
      return;
    }

    space.unmapRange(r0, r0 + size);
    machine.setRet(0);
    return;

  // mprotect(addr, len, prot): W^X is not enforced, as for a process without
  // the hardened runtime
  case guest::Call::MPROTECT:
    if (badRange) {
      machine.setRet(-darwin::INVALID_ARGUMENT);
    } else if ((r2 & MEM_W) && space.fileMapped(r0, r0 + size, true)) {
      // MAP_SHARED of a file that was opened read-only
      machine.setRet(-darwin::PERMISSION_DENIED);
    } else if (!size || m.protect(r0, size, (int)(r2 & MEM_ALL))) {
      if (size && (r2 & MEM_X))
        m.codeAdded(r0, size);

      machine.setRet(0);
    } else {
      machine.setRet(-darwin::NO_MEMORY);
    }

    return;

  // msync(addr, len, flags): the host writes the pages of shared file mappings
  // back
  case guest::Call::MSYNC:
    if (badRange || (r2 & ~(uint64_t)DARWIN_MS_ALL) ||
        (r2 & (DARWIN_MS_ASYNC | DARWIN_MS_SYNC)) ==
            (DARWIN_MS_ASYNC | DARWIN_MS_SYNC)) {
      machine.setRet(-darwin::INVALID_ARGUMENT);
      return;
    }

    if (!m.covered(r0, size)) {
      machine.setRet(-darwin::NO_MEMORY);
      return;
    }

    for (auto &f : space.fileMaps) {
      uint64_t a = std::max(f.first, r0), e = std::min(f.second.end, r0 + size);
      uint8_t *p = a < e ? m.hostPtr(a, e - a, false) : nullptr;

      // the host wants the start of one of its pages, which can be larger than
      // the guest's
      if (p) {
        const uintptr_t head = (uintptr_t)p % (uintptr_t)sysconf(_SC_PAGESIZE);
        msync(p - head, e - a + head,
              r2 & DARWIN_MS_ASYNC ? MS_ASYNC : MS_SYNC);
      }
    }

    machine.setRet(0);
    return;

  // mincore(addr, len, vec): never fails on Darwin; pages that are not mapped
  // read as 0x80
  case guest::Call::MINCORE: {
    uint64_t first = r0 - r0 % page;

    if (r1 == 0 || r0 + r1 < r0) {
      machine.setRet(0);
      return;
    }

    uint64_t pages = (roundup(r0 + r1, page) - first) / page;
    std::vector<uint8_t> vec(pages, 0x80);

    for (uint64_t i = 0; i < pages; i++) {
      uint64_t p = first + i * page;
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
          for (uint8_t c : pg) {
            if (c) {
              vec[i] = space.fileMapped(p, p + page, false) ? 0x03 : 0x87;
              break;
            }
          }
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
            vec[i] = space.fileMapped(p, p + page, false) ? 0x03 : 0x87;
        }
      }
#endif
    }

    machine.setRet(m.store(r2, vec.data(), vec.size()) ? 0
                                                       : -darwin::BAD_ADDRESS);
    return;
  }

  // mlock, munlock(addr, len): the address is rounded down; nothing is locked
  case guest::Call::MLOCK:
  case guest::Call::MUNLOCK:
  // minherit(addr, len, inherit): accepted, fork copies all memory
  case guest::Call::MINHERIT: {
    uint64_t a = r0 - r0 % page, e = roundup(r0 + r1, page);

    if (e < a || (num == guest::Call::MINHERIT && r2 > DARWIN_INHERIT_NONE))
      machine.setRet(-darwin::INVALID_ARGUMENT);
    else if (!m.covered(a, e - a))
      machine.setRet(num == guest::Call::MINHERIT ? -darwin::INVALID_ARGUMENT
                                                  : -darwin::NO_MEMORY);
    else
      machine.setRet(0);

    return;
  }

  // madvise(addr, len, advice) as on macOS 26: the pages keep their contents,
  // also for MADV_DONTNEED, MADV_FREE and MADV_FREE_REUSABLE; MADV_ZERO zeroes
  // them. The address is rounded down to a page.
  case guest::Call::MADVISE: {
    uint64_t a = r0 & ~(page - 1), e = roundup(r0 + r1, page);
    int advice = (int)r2;

    if (advice == DARWIN_PAGEOUT)
      machine.setRet(-darwin::NOT_SUPPORTED);
    else if (advice < 0 || advice > DARWIN_ZERO)
      machine.setRet(-darwin::INVALID_ARGUMENT);
    else if (r1 == 0)
      machine.setRet(0);
    else if (r0 + r1 < r0 || e < a || !m.covered(a, e - a))
      machine.setRet(-darwin::INVALID_ARGUMENT);
    else if (advice != DARWIN_ZERO)
      machine.setRet(0);
    else if (space.fileMapped(a, e, false))
      machine.setRet(-darwin::NOT_PERMITTED);
    else
      machine.setRet(m.discard(a, e - a) ? 0 : -darwin::INVALID_ARGUMENT);

    return;
  }

  // mrun_discard(addr, len): the heap gives free pages back; they read zeros.
  // The pages of a shared file mapping are skipped.
  case guest::Call::DISCARD:
    if (badRange || !m.covered(r0, size)) {
      machine.setRet(-darwin::INVALID_ARGUMENT);
      return;
    }

    if (!space.fileMapped(r0, r0 + size, false)) {
      m.discard(r0, size);
    } else {
      for (uint64_t p = r0; p < r0 + size; p += page)
        if (!space.fileMapped(p, p + page, false))
          m.discard(p, page);
    }

    machine.setRet(0);
    return;

  // The Mach VM calls return a kern_return_t, unlike mmap.
  case guest::Call::VM_QUERY:
    sysVmQuery(r0, r1, r2);
    return;

  // sys_icache_invalidate(addr, len): code that the program wrote. With
  // --native the helper has flushed the instruction cache (flush_code in
  // native-runner/helper.c).
  case guest::Call::CACHE_FLUSH:
    m.codeChanged(r0, r1);
    m.codeAdded(r0, r1);
    machine.setRet(0);
    return;

  // vm_allocate(&addr, size): anywhere, the address is returned in *addr
  case guest::Call::VM_ALLOCATE: {
    // the whole pages, as on Darwin
    const uint64_t length = roundup(size, page);
    uint64_t pg = std::max(VmBase / page, space.vmFloor), n = length / page;

    if (pg + n > VmLimit / page)
      pg = VmBase / page;

    while (pg + n <= VmLimit / page) {
      uint64_t busy = 0;
      bool any = false;

      for (uint64_t p = pg; p < pg + n; p++) {
        if (space.vmPages.count(p) || space.inFar(p * page)) {
          busy = p;
          any = true;
        }
      }

      if (!any)
        break;

      pg = busy + 1;
    }

    uint64_t addr = pg * page;

    if (size == 0 || length < size || length != (size_t)length) {
      machine.setRet(darwin::MACH_NO_SPACE);
      return;
    } // KERN_NO_SPACE

    if (pg + n <= VmLimit / page) {
      m.mmapOrDie(addr, length, MEM_R | MEM_W);

      for (uint64_t p = pg; p < pg + n; p++)
        space.vmPages.insert(p);
    } else {
      // the area of vm_allocate is small: what does not fit there goes where
      // mmap puts its mappings
      space.initMaps();
      AddrRanges &area = machine.arch().wide ? space.highMap : space.lowMap;

      if (!area.alloc(length, page, &addr)) {
        machine.setRet(darwin::MACH_NO_SPACE);
        return;
      }

      if (!m.map(addr, length, MEM_R | MEM_W)) {
        area.cancel(addr, length, page);
        machine.setRet(darwin::MACH_NO_SPACE);
        return;
      }
    }

    m.writeWord(r0, addr, ws);
    machine.setRet(darwin::MACH_SUCCESS);
    return;
  }

  // vm_deallocate(addr, size): also memory of mmap, as on Darwin; pages that
  // are not mapped are skipped
  case guest::Call::VM_DEALLOCATE:
    space.unmapRange(r0 - r0 % page, roundup(r0 + r1, page));
    machine.setRet(darwin::MACH_SUCCESS);
    return;

  // vm_remap(block): block = target, size, src, flags; returns cur and max
  // after them
  case guest::Call::VM_REMAP: {
    uint64_t target = m.readWord(r0, ws), size = m.readWord(r0 + ws, ws),
             src = m.readWord(r0 + 2 * ws, ws),
             flags = m.readWord(r0 + 3 * ws, ws);
    uint64_t lo = target / page, hi = roundup(target + size, page) / page;

    const uint64_t vmFlagsOverwrite = 0x4000;
    bool overwrite = flags == vmFlagsOverwrite;

    if ((flags && !overwrite) || target % page || src % page || size % page) {
      machine.setRet(darwin::MACH_INVALID_ARGUMENT);
      return;
    } // KERN_INVALID_ARGUMENT: only a fixed address

    bool bad = false;
    // A target from vm_allocate that did not fit into its area: only to replace
    // it.
    AddrRanges *area = nullptr;

    if (overwrite && space.mapsReady && lo < hi) {
      for (AddrRanges *r : {&space.lowMap, &space.highMap}) {
        if (r->contains(lo * page, hi * page) &&
            r->covers(lo * page, hi * page)) {
          area = r;
        }
      }
    }

    for (uint64_t p = lo; p < hi && !area; p++) {
      if ((!overwrite && space.vmPages.count(p)) || p * page < VmBase ||
          p * page >= VmLimit) {
        bad = true;
      }
    }

    if (bad) {
      // KERN_NO_SPACE: without VM_FLAGS_OVERWRITE the target must be a free
      // hole
      machine.setRet(darwin::MACH_NO_SPACE);
      return;
    }

    // a copy: the emulator cannot share pages
    Bytes data = m.readBytes(src, size);

    if (area) {
      area->take(lo * page, hi * page, page, [&](uint64_t s, uint64_t n) {
        space.forgetFileMaps(s, s + n);
        m.unmap(s, n);
      });
    } else if (overwrite) {
      space.unmapRange(lo * page, hi * page);
    }

    m.mmapOrDie(target, size, MEM_R | MEM_X);
    m.mustWrite(target, data.data(), data.size());

    for (uint64_t p = lo; p < hi && !area; p++)
      space.vmPages.insert(p);

    m.writeWord(r0 + 4 * ws, MEM_R | MEM_X, ws);
    m.writeWord(r0 + 5 * ws, MEM_ALL, ws);
    machine.setRet(darwin::MACH_SUCCESS);
    return;
  }
  }

  throw Fail(EXIT_BAD_SYSCALL,
             fmt("unknown system call %llu at %s", (unsigned long long)num,
                 machine.where().c_str()));
}
