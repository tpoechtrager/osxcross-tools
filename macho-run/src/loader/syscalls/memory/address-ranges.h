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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_MEMORY_ADDRESS_RANGES_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_MEMORY_ADDRESS_RANGES_H

// The address ranges of mmap: a first-fit allocator over [lo, hi) with a list
// of the free ranges that merges neighbours, and the list of the blocks in use
// (what the program has mapped).

#include "guest/arch.h"
#include <algorithm>
#include <cstdint>
#include <map>
#include <vector>

// One area of mmap. The loader has two, below and above 4 GB (AddressSpace).
// Each block is followed by one guard page that no other block gets. It has no
// lock: the callers hold the lock of the loader.
class AddrRanges {
public:
  // Makes [lo, hi) the area, with nothing in use.
  void init(uint64_t lo, uint64_t hi) {
    freeRanges.clear();
    usedRanges.clear();
    lowest = lo;
    limit = hi;
    freeRanges[lo] = hi;
  }

  // the area [begin(), end())
  uint64_t begin() const { return lowest; }

  uint64_t end() const { return limit; }

  // Whether [a, e) is not empty and lies in the area.
  bool contains(uint64_t a, uint64_t e) const {
    return lowest <= a && a < e && e <= limit;
  }

  // The lowest range of SIZE bytes (a multiple of PageSize) that fits, followed
  // by one page that stays unmapped, or false. The block in use is [*addr,
  // *addr + size). ALIGN, a multiple of PageSize: the range starts at a
  // multiple of it if there is such a range. A size that is up to 64 KB more
  // than a multiple of ALIGN is that of a block with a header: what follows the
  // header is aligned then.
  bool alloc(uint64_t size, uint64_t page, uint64_t *addr, uint64_t align) {
    const uint64_t lead = size % align <= 0x10000 ? size % align : 0;

    for (uint64_t from : {floorAddress, (uint64_t)0}) {
      if (allocFrom(from, size, page, addr, align, lead) ||
          allocFrom(from, size, page, addr, page, 0)) {
        return true;
      }
    }

    return false;
  }

  // the same without a wish for an alignment
  bool alloc(uint64_t size, uint64_t page, uint64_t *addr) {
    return alloc(size, page, addr, page);
  }

  // While ON, alloc returns a range that has been released since then only when
  // no other fits.
  void hold(bool on) {
    heldRanges = on;
    floorAddress = 0;
  }

  // Give back a block that alloc returned and was not used, with its guard
  // page.
  void cancel(uint64_t addr, uint64_t size, uint64_t page) {
    usedRanges.erase(addr);
    put(addr, addr + size + page);
  }

  // Remove [a, e) from the blocks in use and call UNMAP for each part that was
  // in use. The guard page after the end of a block goes back with its last
  // part.
  template <class F>
  void release(uint64_t a, uint64_t e, uint64_t page, F unmap) {
    auto it = usedRanges.upper_bound(a);

    if (it != usedRanges.begin())
      --it;

    while (it != usedRanges.end() && it->first < e) {
      uint64_t s = it->first, t = it->second.end;
      bool guard = it->second.guard;

      if (t <= a) {
        ++it;
        continue;
      }

      uint64_t cs = a > s ? a : s, ce = e < t ? e : t;
      it = usedRanges.erase(it);

      if (s < cs)
        usedRanges[s] = {cs, false}; // the freed range follows it

      if (ce < t)
        usedRanges[ce] = {t, guard};

      unmap(cs, ce - cs);
      put(cs, ce == t && guard ? ce + page : ce);
    }
  }

  // MAP_FIXED: make [a, e) (inside [lo, hi)) one block in use. What was in use
  // there is released first (UNMAP is called for it); a guard page of a block
  // that ends in the range is taken too.
  template <class F> void take(uint64_t a, uint64_t e, uint64_t page, F unmap) {
    release(a, e, page, unmap);

    for (auto &u : usedRanges) {
      if (u.second.guard && a <= u.second.end && u.second.end < e) {
        u.second.guard = false;
        // part of the new block, cut out below
        put(u.second.end, u.second.end + page);
      }
    }

    auto it = freeRanges.upper_bound(a);

    if (it != freeRanges.begin())
      --it;

    while (it != freeRanges.end() && it->first < e) {
      uint64_t s = it->first, t = it->second;

      if (t <= a) {
        ++it;
        continue;
      }

      it = freeRanges.erase(it);

      if (s < a)
        freeRanges[s] = a;

      if (e < t)
        freeRanges[e] = t;
    }

    usedRanges[a] = {e, false};
  }

  // Every page of [a, e) is in use.
  bool covers(uint64_t a, uint64_t e) const {
    while (a < e) {
      auto it = usedRanges.upper_bound(a);

      if (it == usedRanges.begin())
        return false;

      --it;

      if (it->second.end <= a)
        return false;

      a = it->second.end;
    }

    return true;
  }

  // The state as words for another process, and back: load moves W to the word
  // after it.
  void save(std::vector<uint64_t> &out) const {
    out.insert(out.end(),
               {lowest, limit, freeRanges.size(), usedRanges.size()});

    for (auto &f : freeRanges)
      out.insert(out.end(), {f.first, f.second});

    for (auto &u : usedRanges)
      out.insert(out.end(), {u.first, u.second.end, u.second.guard});
  }

  void load(const uint64_t *&w) {
    lowest = w[0];
    limit = w[1];
    uint64_t frees = w[2], uses = w[3];
    freeRanges.clear();
    usedRanges.clear();
    hold(false);

    for (w += 4; frees; frees--, w += 2)
      freeRanges[w[0]] = w[1];

    for (; uses; uses--, w += 3)
      usedRanges[w[0]] = {w[1], w[2] != 0};
  }

private:
  struct Used {
    uint64_t end;
    bool guard; // the page after end is reserved and stays unmapped
  };

  // The range is LEAD bytes before a multiple of ALIGN.
  bool allocFrom(uint64_t from, uint64_t size, uint64_t page, uint64_t *addr,
                 uint64_t align, uint64_t lead) {
    for (auto it = freeRanges.begin(); it != freeRanges.end(); ++it) {
      const uint64_t s = it->first, e = it->second,
                     a = roundup(std::max(s, from) + lead, align) - lead;

      if (a >= e || e - a < size + page)
        continue;

      freeRanges.erase(it);

      if (s < a)
        freeRanges[s] = a;

      if (a + size + page < e)
        freeRanges[a + size + page] = e;

      usedRanges[a] = {a + size, true};
      *addr = a;
      return true;
    }

    return false;
  }

  // Puts [s, e) into the free list and merges it with its neighbours.
  void put(uint64_t s, uint64_t e) {
    if (heldRanges && e > floorAddress)
      floorAddress = e;

    auto n = freeRanges.lower_bound(s);

    if (n != freeRanges.end() && n->first == e) {
      e = n->second;
      n = freeRanges.erase(n);
    }

    if (n != freeRanges.begin()) {
      auto p = std::prev(n);

      if (p->second == s) {
        s = p->first;
        freeRanges.erase(p);
      }
    }

    freeRanges[s] = e;
  }

  uint64_t lowest = 0, limit = 0;
  // the highest end of a range that was released while heldRanges
  uint64_t floorAddress = 0;
  bool heldRanges = false;
  std::map<uint64_t, uint64_t> freeRanges; // start -> end
  std::map<uint64_t, Used> usedRanges;     // start -> end of the blocks in use
};

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_MEMORY_ADDRESS_RANGES_H
