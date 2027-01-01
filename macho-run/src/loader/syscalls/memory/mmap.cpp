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

// AddressSpace::map: the checks of Darwin's mmap, the choice of the address and
// the mapping. The address hint is ignored. See "Allocating addresses" in
// docs/development/loader/memory.md.
#include "core/machine.h"
#include "guest/darwin-errors.h"
#include "syscalls/files/descriptors.h"
#include "syscalls/memory/address-space.h"
#include "syscalls/memory/map-flags.h"
#include <algorithm>
#include <fcntl.h>
#include <sys/stat.h>

template <class Inside, class Outside>
void AddressSpace::forFixedParts(uint64_t addr, uint64_t size, Inside inside,
                                 Outside outside) {
  uint64_t a = addr, e = addr + size;

  for (AddrRanges *area : {&lowMap, &highMap}) {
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
}

int AddressSpace::checkMappedFile(int &fd, bool writes, struct stat &st,
                                  int &mode) const {
  const bool known =
      childFile != AddressSpace::NoChildFile || descriptors.mayBeUsed(fd);
  fd = childFile != AddressSpace::NoChildFile ? childFile : fd;

  if (fd < 0 || !known || (mode = fcntl(fd, F_GETFL)) < 0 || fstat(fd, &st) < 0)
    return darwin::BAD_DESCRIPTOR;

  mode &= O_ACCMODE;

  if (S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode) || S_ISDIR(st.st_mode))
    return darwin::INVALID_ARGUMENT;

  if (mode == O_WRONLY || (writes && mode != O_RDWR))
    return darwin::PERMISSION_DENIED;

  if (!S_ISREG(st.st_mode))
    return darwin::NO_DEVICE;

  return 0;
}

bool AddressSpace::takeFixed(uint64_t addr, uint64_t size) {
  Memory &m = machine.mem();
  const uint64_t page = machine.arch().page;
  auto unmap = [&](uint64_t s, uint64_t n) {
    forgetFileMaps(s, s + n);
    m.unmap(s, n);
  };

  // Inside the areas of mmap, where the loader keeps nothing of its own, or
  // where nothing is mapped (except other such mappings and memory of
  // vm_allocate).
  bool free = addr + size > addr;

  if (free) {
    forFixedParts(
        addr, size,

        [](AddrRanges &, uint64_t, uint64_t) {},
        [&](uint64_t s, uint64_t t) { free = free && farFree(s, t); });
  }

  if (!free)
    return false;

  forFixedParts(
      addr, size,
      [&](AddrRanges &area, uint64_t s, uint64_t t) {
        area.take(s, t, page, unmap);
      },
      [&](uint64_t s, uint64_t t) {
        releaseFar(s, t);
        releaseVm(s, t);
      });

  return true;
}

void AddressSpace::giveBackFixed(uint64_t addr, uint64_t size) {
  const uint64_t page = machine.arch().page;

  forFixedParts(
      addr, size,
      [&](AddrRanges &area, uint64_t s, uint64_t t) {
        area.release(s, t, page, [](uint64_t, uint64_t) {});
      },
      [](uint64_t, uint64_t) {});
}

int64_t AddressSpace::map(uint64_t addr, uint64_t len, int prot, int flags,
                          int fd, uint64_t off, bool low) {
  Memory &m = machine.mem();
  uint64_t page = machine.arch().page, size = roundup(len, page);
  bool anon = flags & DARWIN_MAP_ANON, shared = flags & DARWIN_MAP_SHARED,
       fixed = flags & DARWIN_MAP_FIXED;

  initMaps();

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
    if (const int error =
            checkMappedFile(fd, shared && (prot & MEM_W), st, mode)) {
      return -error;
    }

    // a mapping that only reaches past that is one call, which is fine
    if (!m.fileOffsetFits(off))
      return -darwin::VALUE_TOO_LARGE;
  }

  // Choose the address: MAP_FIXED takes the given one.
  AddrRanges *r = machine.arch().wide && !low ? &highMap : &lowMap;

  if (fixed) {
    if (!takeFixed(addr, size))
      return -darwin::NO_MEMORY;
  } else if (!r->alloc(size, page, &addr,
                       anon && r == &highMap && size >= HugePage ? HugePage
                                                                 : page)) {
    return -darwin::NO_MEMORY;
  }

  // Map. Behind the end of the file there is nothing to copy.
  const uint64_t filebytes = !anon && (uint64_t)st.st_size > off
                                 ? std::min<uint64_t>(size, st.st_size - off)
                                 : 0;
  bool ok;

  if (!anon && shared) {
    ok = m.mapHostFile(addr, size, prot, fd, off, mode == O_RDWR);

    if (ok)
      fileMaps[addr] = {addr + size, mode == O_RDWR};
  } else if (!anon) {
    ok = mapPrivate(addr, size, prot, fd, off, filebytes, st, !fixed);
  } else {
    ok = (shared && m.mapShared(addr, size, prot)) || m.map(addr, size, prot);
  }

  if (ok && !anon && (prot & MEM_X))
    m.codeAdded(addr, filebytes);

  if (ok && fixed) {
    forFixedParts(
        addr, size, [](AddrRanges &, uint64_t, uint64_t) {},
        [&](uint64_t s, uint64_t t) { farMaps[s] = t; });
  }

  if (!ok) {
    if (fixed)
      giveBackFixed(addr, size);
    else
      r->cancel(addr, size, page);

    return anon || !shared ? -darwin::NO_MEMORY : -darwin::NO_DEVICE;
  }

  return (int64_t)addr;
}
