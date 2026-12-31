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
