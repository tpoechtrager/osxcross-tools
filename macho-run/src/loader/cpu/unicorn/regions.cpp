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

// UnicornCpu: the mappings of the program (ranges) and the regions of Unicorn,
// which are a cache of them.
#include "unicorn.h"
#include <algorithm>
#include <vector>
#include <sys/mman.h>
#include <sys/shm.h>
#include "support/bus-guard.h"

bool UnicornCpu::covered(uint64_t a, uint64_t n) const {
  const uint64_t e = a + n;

  if (e < a)
    return false;

  for (auto it = rangeAt(a); a < e; ++it) {
    if (it == ranges.end() || it->first > a)
      return false;

    a = it->second.end;
  }

  return true;
}

bool UnicornCpu::writable(uint64_t a, uint64_t n) const {
  if (!covered(a, n))
    return false;

  for (auto it = rangeAt(a); n && it != ranges.end() && it->first < a + n; ++it)
    if (!(it->second.prot & MEM_W))
      return false;

  return true;
}

void UnicornCpu::split(uint64_t x) {
  auto pt = pieces.upper_bound(x);

  if (pt != pieces.begin() && (--pt)->first < x && x < pt->second.end)
    removePiece(pt);

  auto it = rangeAt(x);

  if (it != ranges.end() && it->first < x) {
    Range r = it->second;
    it->second.end = x;
    it->second.shm = r.shm = false;
    r.p += x - it->first;
    ranges[x] = r;
  }
}

void UnicornCpu::join(uint64_t x) {
  auto it = ranges.find(x);

  if (it == ranges.end() || it == ranges.begin())
    return;

  auto before = std::prev(it);
  Range &b = before->second;

  if (b.end == x && b.p + (x - before->first) == it->second.p &&
      b.sameKind(it->second)) {
    b.end = it->second.end;
    ranges.erase(it);
  }
}

bool UnicornCpu::addPiece(uint64_t s, uint64_t e, const Ranges::iterator &it) {
  if (pieces.size() >= MaxPieces)
    dropPieces();

  if (ucf->mem_map_ptr(uc, s, e - s, up(it->second.prot),
                       it->second.p + (s - it->first)) != UC_ERR_OK) {
    return false;
  }

  pieces[s] = {e, pieceCount++};
  return true;
}

void UnicornCpu::removePiece(std::map<uint64_t, Piece>::iterator pt) {
  const uint64_t s = pt->first, n = pt->second.end - s;

  // the same memory can come back with other contents
  if (rangeAt(s)->second.prot & MEM_X)
    ucf->ctl(uc, UC_CTL_WRITE(UC_CTL_TB_REMOVE_CACHE, 2), s, s + n);

  ucf->mem_unmap(uc, s, n);
  pieces.erase(pt);
}

void UnicornCpu::dropPieces() {
  std::vector<std::pair<uint64_t, uint64_t>> data, code; // age, start

  for (auto &p : pieces) {
    (rangeAt(p.first)->second.prot & MEM_X ? code : data)
        .push_back({p.second.age, p.first});
  }

  size_t n = MaxPieces / 2;
  const uint64_t pc = reg(Reg::PC) & ~1ull;

  for (auto *v : {&data, &code}) {
    std::sort(v->begin(), v->end());

    for (auto &p : *v) {
      auto pt = pieces.find(p.second);

      // The code around the pc: a translated block can reach into the next
      // page.
      if (n && (v == &data || pc + 8192 < pt->first ||
                pc >= pt->second.end + 8192)) {
        removePiece(pt);
        n--;
      }
    }
  }
}

bool UnicornCpu::touch(uint64_t a, uint64_t n) {
  bool added = false;

  for (uint64_t x = a; x < a + n;) {
    auto it = rangeAt(x);

    if (it == ranges.end())
      break;

    auto next = pieces.upper_bound(x);

    if (next != pieces.begin() && std::prev(next)->second.end > x) {
      x = std::prev(next)->second.end;
      continue;
    }

    uint64_t s = it->first, e = it->second.end;

    if (e - s >= LazyMap) {
      const uint64_t cell = x & ~(LazyPiece - 1);
      s = std::max(s, cell);
      e = std::min(e, cell + LazyPiece);
    }

    if (next != pieces.begin())
      s = std::max(s, std::prev(next)->second.end);

    if (next != pieces.end())
      e = std::min(e, next->first);

    // Unicorn cannot get the signal of a page that the file does not have:
    // the access fails here instead.
    if (it->second.file && (e = std::min(e, fileEnd(it, x, e))) <= x)
      break;

    if (!addPiece(s, e, it))
      break;

    added = true;
    x = e;
  }

  return added;
}

uint64_t UnicornCpu::fileEnd(const Ranges::iterator &it, uint64_t x,
                             uint64_t end) {
  const uint64_t hp = hostPage(),
                 at = (uintptr_t)(it->second.p + (x - it->first)) % hp;
  auto has = [&](uint64_t a) {
    return fileHas(it->second.p + (a - it->first));
  };

  if (!has(x) && !coverTail(x))
    return x;

  if (has(end - 1))
    return end;

  // the file has the page LO after that of X, but not HI
  uint64_t lo = 0, hi = (end - 1 - x + at) / hp;

  while (hi - lo > 1) {
    const uint64_t mid = lo + (hi - lo) / 2;
    (has(x - at + mid * hp) ? lo : hi) = mid;
  }

  return x - at + hi * hp;
}

bool UnicornCpu::addRange(uint64_t addr, uint64_t size, const Range &r) {
  auto next = ranges.lower_bound(addr);

  if ((next != ranges.end() && next->first < addr + size) ||
      rangeAt(addr) != ranges.end()) {
    return false;
  }

  ranges[addr] = r;

  if (size < LazyMap && r.prot && pieces.size() < MaxPieces)
    touch(addr, size);

  return true;
}

void UnicornCpu::releaseHost(uint8_t *p, uint64_t n) {
  const uintptr_t mask = (uintptr_t)hostPage() - 1, a = (uintptr_t)p,
                  e = a + (uintptr_t)n;
  uintptr_t lo = a & ~mask, hi = (e + mask) & ~mask;

  if (lo != a || hi != e) {
    for (auto &r : ranges) {
      const uintptr_t s = (uintptr_t)r.second.p,
                      t = s + (uintptr_t)(r.second.end - r.first);

      if (s < a && t > lo)
        lo = (a + mask) & ~mask;

      if (t > e && s < hi)
        hi = e & ~mask;
    }
  }

  if (lo < hi)
    munmap((void *)lo, hi - lo);
}

bool UnicornCpu::protect(uint64_t addr, uint64_t size, int prot) {
  if (!covered(addr, size))
    return false;

  const uint64_t e = addr + size;

  // Code that was translated while the page was executable would still run.
  if (!(prot & MEM_X))
    removeCode(addr, size);

  split(addr);
  split(e);

  for (auto it = ranges.find(addr); it != ranges.end() && it->first < e; ++it)
    it->second.prot = prot;

  for (auto pt = pieces.lower_bound(addr); pt != pieces.end() && pt->first < e;
       ++pt) {
    if (ucf->mem_protect(uc, pt->first, pt->second.end - pt->first, up(prot)) !=
        UC_ERR_OK) {
      return false;
    }
  }

  for (auto it = ranges.find(addr); it != ranges.end() && it->first < e;) {
    const uint64_t start = it->first;
    ++it;
    join(start);
  }

  join(e);

  if (pieces.size() >= MaxPieces)
    dropPieces();

  // Unicorn checks the permission only where it fills the TLB, and flushes
  // the TLB only when the right to write changes: a page that was read would
  // stay readable after PROT_NONE. After removeCode, which fills the TLB.
  if (!(prot & MEM_R) || !(prot & MEM_X))
    flushTlb();

  return true;
}

void UnicornCpu::removeCode(uint64_t addr, uint64_t size) {
  auto pt = pieces.upper_bound(addr);

  if (pt != pieces.begin())
    --pt;

  for (; pt != pieces.end() && pt->first < addr + size; ++pt) {
    const uint64_t s = std::max(addr, pt->first),
                   e = std::min(addr + size, pt->second.end);

    if (s < e && (rangeAt(s)->second.prot & MEM_X))
      ucf->ctl(uc, UC_CTL_WRITE(UC_CTL_TB_REMOVE_CACHE, 2), s, e);
  }
}

void UnicornCpu::changed(const Ranges::iterator &it, uint64_t s, uint64_t e) {
  if (it->second.prot & MEM_X) {
    removeCode(s, e - s);

    // removing translations fills the TLB without a check of the permission
    if (!(it->second.prot & MEM_R))
      flushTlb();
  }
}

void UnicornCpu::codeAdded(uint64_t addr, uint64_t size) {
  if (minMax)
    minMax->scan(addr, size);
}

void UnicornCpu::flushTlb() { ucf->ctl(uc, UC_CTL_WRITE(UC_CTL_TLB_FLUSH, 0)); }

bool UnicornCpu::unmap(uint64_t addr, uint64_t size) {
  if (!covered(addr, size))
    return false;

  const uint64_t e = addr + size;
  auto whole = rangeAt(addr);

  if (size && whole->second.shm && whole->first == addr &&
      whole->second.end == e) {
    shmdt(whole->second.p); // macOS does not count an munmap as a detach
  }

  split(addr);
  split(e);

  for (auto pt = pieces.lower_bound(addr);
       pt != pieces.end() && pt->first < e;) {
    auto next = std::next(pt);
    removePiece(pt);
    pt = next;
  }

  for (auto it = ranges.lower_bound(addr);
       it != ranges.end() && it->first < e;) {
    uint8_t *p = it->second.p;
    const uint64_t n = it->second.end - it->first;
    it = ranges.erase(it);
    releaseHost(p, n);
  }

  return true;
}

bool UnicornCpu::region(uint64_t addr, uint64_t *start, uint64_t *end,
                        int *prot) {
  auto it = rangeAt(addr);

  if (it == ranges.end() && (it = ranges.upper_bound(addr)) == ranges.end())
    return false;

  *start = it->first;
  *end = it->second.end;
  *prot = it->second.prot;
  return true;
}

void UnicornCpu::filesCut() {
  for (auto pt = pieces.begin(); pt != pieces.end();) {
    auto next = std::next(pt);

    if (rangeAt(pt->first)->second.file)
      removePiece(pt);

    pt = next;
  }
}
