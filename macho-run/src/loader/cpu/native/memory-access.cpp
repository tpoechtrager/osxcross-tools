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

// Reads and writes of the memory of a native program, and its list of mappings.

#ifdef __linux__
#include "native.h"
#include "support/bus-guard.h"
#include "support/own-descriptors.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace native {
uint8_t *NativeCpu::hostPtr(uint64_t addr, size_t n, bool write) {
  Region *r = find(addr);

  if (!r || !r->local || addr + n < addr)
    return nullptr;

  uint8_t *p = r->local + (addr - r->start);
  bool file = r->file, lazy = r->lazy, readOnly = r->readOnly;

  // the pieces of one mapping are neighbours here too
  while (addr + n > r->end) {
    Region *next = find(r->end);

    if (!next || next->local != r->local + (r->end - r->start))
      return nullptr;

    r = next;
    file |= r->file;
    lazy |= r->lazy;
    readOnly |= r->readOnly;
  }

  if (write && readOnly)
    return nullptr;

  if (n && (file || lazy) && !fileHas(p + n - 1))
    coverTail(addr + n - 1);

  if (write) {
    promote(addr, n);

    if (lazy && n) {
      promoteLazy(addr, n);

      if (find(addr + n - 1)->lazy)
        return nullptr; // behind the end of the file
    }
  }

  return p;
}

bool NativeCpu::read(uint64_t addr, void *buf, size_t n) {
  if (!covered(addr, n))
    return false;

  uint8_t *out = (uint8_t *)buf;

  while (n) {
    Region *r = find(addr);
    size_t k = (size_t)std::min<uint64_t>(n, r->end - addr);

    if (r->file || r->lazy) {
      if (!copyFile(addr, r->local + (addr - r->start), out, k, false))
        return false;
    } else if (r->local) {
      memcpy(out, r->local + (addr - r->start), k);
    } else {
      memset(out, 0, k);
    }

    out += k;
    addr += k;
    n -= k;
  }

  return true;
}

bool NativeCpu::write(uint64_t addr, const void *buf, size_t n) {
  return covered(addr, n) && writeMapped(addr, buf, n);
}

bool NativeCpu::store(uint64_t addr, const void *buf, size_t n) {
  if (!covered(addr, n))
    return false;

  // The child of a vfork does not know that a mapping of its parent is lazy,
  // and takes it for a read-only one.
  if (!writable(addr, n)) {
    const uint64_t a = addr & ~(PageSize - 1),
                   e = (addr + n + PageSize - 1) & ~(PageSize - 1);

    if (!isVforkChild() || !promoteInParent(a, e - a) || !writable(addr, n))
      return false;
  }

  return writeMapped(addr, buf, n);
}

bool NativeCpu::writeMapped(uint64_t addr, const void *buf, size_t n) {
  if (!commit(addr, n))
    return false;

  promote(addr, n);
  promoteLazy(addr, n);
  const uint8_t *in = (const uint8_t *)buf;

  while (n) {
    Region *r = find(addr);
    size_t k = (size_t)std::min<uint64_t>(n, r->end - addr);
    uint8_t *p = r->local + (addr - r->start);

    // copyFile can split the region.
    if (r->lazy || r->readOnly ||
        (r->file && !copyFile(addr, p, (void *)in, k, true))) {
      return false;
    }

    if (!r->file)
      memcpy(p, in, k);

    if (r->prot & MEM_X)
      flush(p, k);

    in += k;
    addr += k;
    n -= k;
  }

  return true;
}

// The mappings of the helper process, which hold those of the program, as the
// kernel lists them. Before the helper runs: those of the program and the area
// of the helper. What is not the program's (the helper, its stack, the vdso and
// vvar pages, some of which fault when read) has no access for the program.
bool NativeCpu::region(uint64_t addr, uint64_t *start, uint64_t *end,
                       int *prot) {
  const bool found = hostRegion(addr, start, end, prot);
  auto it = stubAreas.upper_bound(addr);

  if (it != stubAreas.begin() && std::prev(it)->second > addr)
    --it;

  // The helper may not have mapped the area yet.
  if (it != stubAreas.end() && (!found || it->first < *start)) {
    *start = it->first;
    *end = it->second;
    *prot = 0;
    return true;
  }

  return found;
}

bool NativeCpu::hostRegion(uint64_t addr, uint64_t *start, uint64_t *end,
                           int *prot) {
  FILE *f =
      pid > 0 ? fopen(fmt("/proc/%d/maps", (int)pid).c_str(), "re") : nullptr;

  if (f) {
    char line[512];
    bool found = false;

    while (!found && fgets(line, sizeof line, f)) {
      unsigned long long s, e;
      char p[5];

      if (sscanf(line, "%llx-%llx %4s", &s, &e, p) == 3 && e > addr) {
        *start = s;
        *end = e;
        *prot = !find(s)
                    ? 0
                    : (p[0] == 'r' ? MEM_R : 0) | (p[1] == 'w' ? MEM_W : 0) |
                          (p[2] == 'x' ? MEM_X : 0);
        found = true;
      }
    }

    fclose(f);
    return found;
  }

  auto it = regions.upper_bound(addr);

  if (it != regions.begin() && std::prev(it)->second.end > addr)
    --it;

  bool helperFirst =
      area.hi > addr && (it == regions.end() || area.lo < it->first);

  if (helperFirst) {
    *start = area.lo;
    *end = area.hi;
    *prot = 0;
  } else if (it != regions.end()) {
    *start = it->first;
    *end = it->second.end;
    *prot = it->second.prot;
  }

  return helperFirst || it != regions.end();
}

// The kernel maps the vdso and its data at a random address of the area of
// mmap, which is 16 TB wide on x86_64. ThreadSanitizer maps most of that area
// at fixed addresses. The helper makes its system calls itself and has its own
// return from signal handlers. The kernel can only remove such a mapping as a
// whole.
bool NativeCpu::vacate(uint64_t start, uint64_t end) {
  auto it = regions.lower_bound(start);

  if (it != regions.end() && it->first < end)
    return true; // removed already, but the helper has not done it yet

  LoaderFdLimit raised;
  FILE *f =
      pid > 0 ? fopen(fmt("/proc/%d/maps", (int)pid).c_str(), "re") : nullptr;
  char line[512];
  bool found = false;

  while (f && !found && fgets(line, sizeof line, f)) {
    unsigned long long s, e;
    found = sscanf(line, "%llx-%llx", &s, &e) == 2 && s == start && e == end &&
            (strstr(line, "[vdso]") || strstr(line, "[vvar"));
  }

  if (f)
    fclose(f);

  if (found) {
    ops.push_back(
        {MappingOp::UNMAP, start, end - start, 0, -1, false, nullptr, false});
  }

  return found;
}

NativeCpu::Region *NativeCpu::find(uint64_t addr) {
  return const_cast<Region *>(static_cast<const NativeCpu *>(this)->find(addr));
}

const NativeCpu::Region *NativeCpu::find(uint64_t addr) const {
  auto it = regions.upper_bound(addr);

  if (it == regions.begin())
    return nullptr;

  --it;
  return addr < it->second.end ? &it->second : nullptr;
}

bool NativeCpu::covered(uint64_t addr, uint64_t size) const {
  uint64_t end = addr + size;

  if (end < addr)
    return false;
  while (addr < end) {
    const Region *r = find(addr);

    if (!r)
      return false;

    addr = r->end;
  }

  return true;
}

bool NativeCpu::writable(uint64_t addr, uint64_t size) const {
  const uint64_t end = addr + size;

  if (end < addr)
    return false;

  while (addr < end) {
    const Region *r = find(addr);

    if (!r || !(r->prot & MEM_W))
      return false;

    addr = r->end;
  }

  return true;
}
} // namespace native
#endif
