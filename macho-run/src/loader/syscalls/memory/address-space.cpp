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

#include "syscalls/memory/address-space.h"
#include "core/machine.h"
#include "guest/darwin-errors.h"
#include <sys/mman.h>
#include <sys/shm.h>
#include <unistd.h>
#include <algorithm>

namespace {
// Removes [a, e) from MAP, whose ranges are keyed by their start and have an
// end. What a range has outside stays.
template <class T>
void cutRanges(std::map<uint64_t, T> &map, uint64_t a, uint64_t e) {
  auto it = map.upper_bound(a);

  if (it != map.begin())
    --it;

  while (it != map.end() && it->first < e) {
    const uint64_t s = it->first;
    T range = it->second;

    if (range.end <= a) {
      ++it;
      continue;
    }

    it = map.erase(it);

    if (e < range.end)
      map.emplace(e, range);

    if (s < a) {
      range.end = a;
      map.emplace(s, range);
    }
  }
}
} // namespace

// A MAP_SHARED mapping of a file overlaps [a, e); READ_ONLY_ONLY: one of a
// descriptor that was not open for writing.
bool AddressSpace::fileMapped(uint64_t a, uint64_t e, bool readOnlyOnly) {
  auto it = fileMaps.upper_bound(a);

  if (it != fileMaps.begin())
    --it;

  for (; it != fileMaps.end() && it->first < e; ++it)
    if (it->second.end > a && (!readOnlyOnly || !it->second.writable))
      return true;

  return false;
}

void AddressSpace::forgetFileMaps(uint64_t a, uint64_t e) {
  shmMaps.erase(shmMaps.lower_bound(a), shmMaps.lower_bound(e));
  shmIds.erase(shmIds.lower_bound(a), shmIds.lower_bound(e));
  machine.mem().forgetTails(a, e);
  cutRanges(fileMaps, a, e);
  cutRanges(privateMaps, a, e);
}

// munmap and vm_deallocate: the mappings of mmap and of vm_allocate in [a, e).
// What is not mapped is skipped.
void AddressSpace::unmapRange(uint64_t a, uint64_t e) {
  Memory &m = machine.mem();
  uint64_t page = machine.arch().page;
  auto unmap = [&](uint64_t s, uint64_t n) {
    forgetFileMaps(s, s + n);
    m.unmap(s, n);
  };

  if (mapsReady) {
    lowMap.release(a, e, page, unmap);
    highMap.release(a, e, page, unmap);
  }

  releaseFar(a, e);
  releaseVm(a, e);
}

// The pages of vm_allocate in [a, e).
void AddressSpace::releaseVm(uint64_t a, uint64_t e) {
  Memory &m = machine.mem();
  uint64_t page = machine.arch().page;

  // Runs of pages in one call: Unicorn splits its region at every call.
  for (auto it = vmPages.lower_bound(a / page);
       it != vmPages.end() && *it < e / page;) {
    uint64_t first = *it, next = first;

    while (it != vmPages.end() && *it == next && next < e / page) {
      it = vmPages.erase(it);
      next++;
    }

    if (sharing)
      vmFloor = std::max(vmFloor, next);

    m.unmap(first * page, (next - first) * page);
  }
}

void AddressSpace::initMaps() {
  if (!mapsReady) {
    lowMap.init(HeapBase, HeapLimit);
    highMap.init(Heap64Base, deviceLayout ? DeviceVmMax : Heap64Limit);
    mapsReady = true;
  }
}

// MORE children of vfork use the memory of this process. Such a child takes
// over a change of the mappings at its next system call or fault. Until then it
// would still reach the old memory at an address that has been unmapped and
// given out again, so released addresses are not reused in that time.
void AddressSpace::share(int more) {
  const bool before = sharing != 0;
  sharing += more;

  if (before != (sharing != 0)) {
    lowMap.hold(sharing != 0);
    highMap.hold(sharing != 0);
    vmFloor = 0;
  }
}

// Every container as its number of words and the words.
std::vector<uint64_t> AddressSpace::save() const {
  std::vector<uint64_t> out = {mapsReady};

  for (const AddrRanges *r : {&lowMap, &highMap})
    r->save(out);

  out.push_back(vmPages.size());
  out.insert(out.end(), vmPages.begin(), vmPages.end());

  for (const std::map<uint64_t, uint64_t> *m : {&farMaps, &shmMaps}) {
    out.push_back(m->size());

    for (auto &e : *m)
      out.insert(out.end(), {e.first, e.second});
  }

  out.push_back(shmIds.size());

  for (auto &e : shmIds)
    out.insert(out.end(), {e.first, (uint64_t)e.second});

  out.push_back(fileMaps.size());

  for (auto &e : fileMaps)
    out.insert(out.end(), {e.first, e.second.end, e.second.writable});

  return out;
}

void AddressSpace::load(const std::vector<uint64_t> &words) {
  const uint64_t *w = words.data();
  mapsReady = *w++ != 0;

  for (AddrRanges *r : {&lowMap, &highMap})
    r->load(w);

  vmPages.clear();
  farMaps.clear();
  shmMaps.clear();
  shmIds.clear();
  fileMaps.clear();

  for (uint64_t n = *w++; n; n--)
    vmPages.insert(*w++);

  for (std::map<uint64_t, uint64_t> *m : {&farMaps, &shmMaps})
    for (uint64_t n = *w++; n; n--, w += 2)
      (*m)[w[0]] = w[1];

  for (uint64_t n = *w++; n; n--, w += 2)
    shmIds[w[0]] = (int)w[1];

  for (uint64_t n = *w++; n; n--, w += 3)
    fileMaps[w[0]] = {w[1], w[2] != 0};
}

void AddressSpace::sync(uint64_t start, uint64_t end, bool async) {
  Memory &m = machine.mem();

  for (auto &f : fileMaps) {
    uint64_t a = std::max(f.first, start), e = std::min(f.second.end, end);
    uint8_t *p = a < e ? m.hostPtr(a, e - a, false) : nullptr;

    // the host wants the start of one of its pages, which can be larger than
    // the guest's
    if (p) {
      const uintptr_t head = (uintptr_t)p % (uintptr_t)sysconf(_SC_PAGESIZE);
      msync(p - head, e - a + head, async ? MS_ASYNC : MS_SYNC);
    }
  }
}

bool AddressSpace::allocate(uint64_t size, uint64_t &addr) {
  Memory &m = machine.mem();
  const uint64_t page = machine.arch().page;
  // the whole pages, as on Darwin
  const uint64_t length = roundup(size, page);
  uint64_t pg = std::max(VmBase / page, vmFloor), n = length / page;

  if (pg + n > VmLimit / page)
    pg = VmBase / page;

  while (pg + n <= VmLimit / page) {
    uint64_t busy = 0;
    bool any = false;

    for (uint64_t p = pg; p < pg + n; p++) {
      if (vmPages.count(p) || inFar(p * page)) {
        busy = p;
        any = true;
      }
    }

    if (!any)
      break;

    pg = busy + 1;
  }

  addr = pg * page;

  if (size == 0 || length < size || length != (size_t)length)
    return false;

  if (pg + n <= VmLimit / page) {
    m.mmapOrDie(addr, length, MEM_R | MEM_W);

    for (uint64_t p = pg; p < pg + n; p++)
      vmPages.insert(p);
  } else {
    // the area of vm_allocate is small: what does not fit there goes where
    // mmap puts its mappings
    initMaps();
    AddrRanges &area = machine.arch().wide ? highMap : lowMap;

    if (!area.alloc(length, page, &addr))
      return false;

    if (!m.map(addr, length, MEM_R | MEM_W)) {
      area.cancel(addr, length, page);
      return false;
    }
  }

  return true;
}

bool AddressSpace::remap(uint64_t target, uint64_t size, uint64_t src,
                         bool overwrite) {
  Memory &m = machine.mem();
  const uint64_t page = machine.arch().page;
  uint64_t lo = target / page, hi = roundup(target + size, page) / page;

  bool bad = false;
  // A target from vm_allocate that did not fit into its area: only to replace
  // it.
  AddrRanges *area = nullptr;

  if (overwrite && mapsReady && lo < hi) {
    for (AddrRanges *r : {&lowMap, &highMap})
      if (r->contains(lo * page, hi * page) && r->covers(lo * page, hi * page))
        area = r;
  }

  for (uint64_t p = lo; p < hi && !area; p++) {
    if ((!overwrite && vmPages.count(p)) || p * page < VmBase ||
        p * page >= VmLimit) {
      bad = true;
    }
  }

  if (bad) {
    // KERN_NO_SPACE: without VM_FLAGS_OVERWRITE the target must be a free
    // hole
    return false;
  }

  // a copy: the emulator cannot share pages
  Bytes data = m.readBytes(src, size);

  if (area) {
    area->take(lo * page, hi * page, page, [&](uint64_t s, uint64_t n) {
      forgetFileMaps(s, s + n);
      m.unmap(s, n);
    });
  } else if (overwrite) {
    unmapRange(lo * page, hi * page);
  }

  m.mmapOrDie(target, size, MEM_R | MEM_X);
  m.mustWrite(target, data.data(), data.size());

  for (uint64_t p = lo; p < hi && !area; p++)
    vmPages.insert(p);

  return true;
}

// shmat: the segment at ADDR (SHM_RND rounds it down) or at a free address of
// the area of mmap. Returns the address or -errno.
int64_t AddressSpace::attachShm(int id, uint64_t addr, int flags,
                                uint64_t bytes) {
  Memory &m = machine.mem();
  uint64_t page = machine.arch().page;
  initMaps();
  uint64_t size = roundup(bytes, page);
  bool readOnly = flags & SHM_RDONLY;
  AddrRanges *r = machine.arch().wide ? &highMap : &lowMap;
  auto unused = [](uint64_t, uint64_t) {};

  if (addr) {
    if (flags & SHM_RND)
      addr -= addr % page;

    if (addr % page || addr + size < addr ||
        (!r->contains(addr, addr + size) &&
         !(r = &lowMap)->contains(addr, addr + size))) {
      return -darwin::INVALID_ARGUMENT;
    }

    uint8_t b;

    for (uint64_t p = addr; p < addr + size; p += page)
      if (m.read(p, &b, 1))
        return -darwin::INVALID_ARGUMENT;

    r->take(addr, addr + size, page, unused);
  } else if (!r->alloc(size, page, &addr)) {
    return -darwin::NO_MEMORY;
  }

  if (!m.mapShm(addr, size, readOnly ? MEM_R : MEM_R | MEM_W, id, bytes,
                readOnly)) {
    r->release(addr, addr + size, page, unused);
    return -darwin::NO_MEMORY;
  }

  shmMaps[addr] = size;
  shmIds[addr] = id;
  // mprotect refuses to make a read-only attachment writable
  fileMaps[addr] = {addr + size, !readOnly};
  return (int64_t)addr;
}

int64_t AddressSpace::detachShm(uint64_t addr) {
  auto it = shmMaps.find(addr);

  if (it == shmMaps.end())
    return -darwin::INVALID_ARGUMENT;

  unmapRange(it->first, it->first + it->second); // forgets the entry
  return 0;
}

uint64_t AddressSpace::attachmentsOfShm(int id) const {
  uint64_t n = 0;

  for (auto &s : shmIds)
    n += s.second == id;

  return n;
}
