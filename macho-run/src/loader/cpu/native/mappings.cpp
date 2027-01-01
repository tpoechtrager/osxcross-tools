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

// The mappings of a native program: memfds that the loader and the helper map.

#ifdef __linux__
#include "native.h"
#include "support/bus-guard.h"
#include "support/own-descriptors.h"
#include <algorithm>
#include <sys/mman.h>
#include <sys/resource.h>

#ifdef MAP_POPULATE
#define POPULATE MAP_POPULATE
#else
#define POPULATE 0
#endif

namespace native {
NativeCpu::Backing::~Backing() {
  if (fd >= 0)
    close(fd);
}

NativeCpu::FileSizeLimit::FileSizeLimit() {
  if (getrlimit(RLIMIT_FSIZE, &old) == 0 && old.rlim_cur != old.rlim_max) {
    rlimit rl = {old.rlim_max, old.rlim_max};
    changed = setrlimit(RLIMIT_FSIZE, &rl) == 0;
  }
}

NativeCpu::FileSizeLimit::~FileSizeLimit() {
  if (changed) {
    int e = errno;
    setrlimit(RLIMIT_FSIZE, &old);
    errno = e;
  }
}

// A new memfd of at least SIZE bytes, and of WANTED bytes if the limit for
// files allows it.
std::shared_ptr<NativeCpu::Backing> NativeCpu::newBacking(uint64_t size,
                                                          uint64_t wanted) {
  FileSizeLimit raised;
  auto b = std::make_shared<Backing>();
  b->size =
      std::max(size, std::min(std::max(size, wanted),
                              (uint64_t)raised.old.rlim_max & ~(PageSize - 1)));

  if (b->size > raised.old.rlim_max) // ftruncate would send SIGXFSZ
    return nullptr;

  {
    LoaderFdLimit raisedFds;
    b->fd = loaderFd(memfd_create("macho-run-guest", MFD_CLOEXEC));
  }

  return b->fd >= 0 && ftruncate(b->fd, (off_t)b->size) == 0 ? b : nullptr;
}

// How many memfds allocate() uses at most: one without real threads, and few
// with a low limit for descriptors (ulimit -Hn), of which the loader has as
// many as there are below fdBase().
unsigned NativeCpu::arenaCount() const {
  return real ? std::max(1u,
                         std::min((unsigned)MaxArenas, (unsigned)fdBase() / 32))
              : 1;
}

// What to add to OFF, the offset for a mapping of SIZE bytes at ADDR, so that
// the kernel can use huge pages for it.
uint64_t NativeCpu::hugeGap(uint64_t addr, uint64_t size, uint64_t off) {
  return size >= HugePage ? (addr - off) % HugePage : 0;
}

// SIZE bytes of zeros for a mapping at ADDR: part of a memfd that many mappings
// share, so that the loader can keep the descriptor (fork copies the memory
// through it).
bool NativeCpu::allocate(uint64_t addr, uint64_t size,
                         std::shared_ptr<Backing> &mem, uint64_t &off) {
  if (size > ArenaSize / 4) {
    mem = newBacking(size, size);
    off = 0;
    return mem != nullptr;
  }

  auto fits = [size](const std::shared_ptr<Backing> &a) {
    return size <= a->size - std::min(a->used, a->size);
  };
  const unsigned i = nextArena++ % arenaCount();

  if (i < arenas.size() && fits(arenas[i])) {
    mem = arenas[i];
  } else if (auto b = newBacking(size, ArenaSize)) {
    mem = b;

    if (i < arenas.size())
      arenas[i] = b;
    else
      arenas.push_back(b);
  } else { // no descriptor left: any that has room
    auto a = std::find_if(arenas.begin(), arenas.end(), fits);

    if (a == arenas.end())
      return false;

    mem = *a;
  }

  const uint64_t gap = hugeGap(addr, size, mem->used);
  off = mem->used;

  // not with a low limit for the size of files
  if (gap + size <= mem->size - off)
    off += gap;

  // the gap keeps the kernel from merging neighbouring mappings, see region()
  mem->used = off + size + PageSize;
  return true;
}

uint64_t NativeCpu::lowestAddress() const { return hostLowestAddress(); }

uint64_t NativeCpu::highestAddress() const {
  return area.hi <= (1ull << 32) ? area.lo : ~0ull;
}

bool NativeCpu::map(uint64_t addr, uint64_t size, int prot) {
  return mapInit(addr, size, prot, nullptr, 0);
}

bool NativeCpu::isShared(uint64_t addr) const {
  auto it = regions.upper_bound(addr);

  if (it == regions.begin())
    return false;

  const Region &r = std::prev(it)->second;
  return addr < r.end && (r.shared || r.file || (!r.mem && r.local));
}

bool NativeCpu::mapShared(uint64_t addr, uint64_t size, int prot) {
  return mapInit(addr, size, prot, nullptr, 0, true);
}

// Nothing is mapped in ADDR..ADDR+SIZE, and the program can have it.
bool NativeCpu::vacant(uint64_t addr, uint64_t size) const {
  const uint64_t end = addr + size;

  if (addr % PageSize || size % PageSize || size == 0 || end < addr ||
      end > (1ull << 47) || (addr < area.hi && end > area.lo)) {
    return false;
  }

  if (!hasRoom()) {
    tooManyMappings();
    return false;
  }

  auto it = regions.lower_bound(addr);
  return (it == regions.end() || it->first >= end) &&
         (it == regions.begin() || std::prev(it)->second.end <= addr);
}

// map, with INITLEN bytes at INIT as the contents. The kernel copies them into
// the pages of the memfd (pwrite) and the mmap maps the pages that exist in one
// call. Writing through the mapping takes a page fault for every page. Not with
// POPULATE false, for contents that the loader hardly touches afterwards.
bool NativeCpu::mapInit(uint64_t addr, uint64_t size, int prot,
                        const uint8_t *init, uint64_t initlen, bool shared,
                        bool populate) {
  uint64_t end = addr + size;

  if (!vacant(addr, size))
    return false;

  if (!initlen && reserves(size, prot, shared))
    return reserve(addr, size);

  std::shared_ptr<Backing> mem;
  uint64_t off = 0;

  if (shared ? !(mem = newBacking(size, size))
             : !allocate(addr, size, mem, off)) {
    return false;
  }

  bool ok = true;

  if (initlen) {
    FileSizeLimit raised;

    for (uint64_t done = 0; ok && done < initlen;) {
      ssize_t k =
          pwrite(mem->fd, init + done, initlen - done, (off_t)(off + done));

      ok = k > 0;
      done += ok ? (uint64_t)k : 0;
    }
  }

  void *p = MAP_FAILED;

  if (ok) {
    const int flags = MAP_SHARED | (initlen && populate ? POPULATE : 0);
    p = mmap(nullptr, size, PROT_READ | PROT_WRITE, flags, mem->fd, (off_t)off);
  }

  if (p == MAP_FAILED)
    return false;

  Region r;
  r.start = addr;
  r.end = end;
  r.prot = prot;
  r.local = (uint8_t *)p;
  r.mem = mem;
  r.off = off;
  r.shared = shared;
  regions[addr] = r;
  if (initlen && (prot & MEM_X))
    flush((uint8_t *)p, initlen);

  pushMap(r);
  return true;
}

bool NativeCpu::reserve(uint64_t addr, uint64_t size) {
  // nothing reads or writes it: the mapping has no access
  auto mem = newBacking(PageSize, PageSize);

  if (!mem)
    return false;

  Region r;
  r.start = addr;
  r.end = addr + size;
  regions[addr] = r;
  ops.push_back(
      {MappingOp::MAP_SHARED_PAGES, addr, size, 0, mem->fd, false, mem, false});
  return true;
}

// Memory for the pages of ADDR..ADDR+SIZE that are only reserved.
bool NativeCpu::commit(uint64_t addr, uint64_t size) {
  const uint64_t a = addr & ~(PageSize - 1),
                 e = (addr + size + PageSize - 1) & ~(PageSize - 1);

  while (size) {
    auto it = regions.upper_bound(a);

    if (it != regions.begin())
      --it;

    while (it != regions.end() && it->first < e &&
           (it->second.local || it->second.end <= a)) {
      ++it;
    }

    if (it == regions.end() || it->first >= e)
      return true;

    const uint64_t s = std::max(it->first, a);
    split(s);
    split(e);
    Region r = regions[s];
    const uint64_t n = r.end - r.start;

    if (!allocate(s, n, r.mem, r.off))
      return false;

    void *p = mmap(nullptr, n, PROT_READ | PROT_WRITE, MAP_SHARED, r.mem->fd,
                   (off_t)r.off);

    if (p == MAP_FAILED)
      return false;

    r.local = (uint8_t *)p;
    regions[s] = r;
    pushMap(r);
  }

  return true;
}

bool NativeCpu::protect(uint64_t addr, uint64_t size, int prot) {
  if (!covered(addr, size) || (prot && !commit(addr, size)))
    return false;

  if ((splits(addr) || splits(addr + size)) && !hasRoom()) {
    tooManyMappings();
    return false;
  }

  if (prot & MEM_W) {
    // a page that the program can write must be seen by this process too
    promote(addr, size);
  }

  if (prot & MEM_X) {
    // the file may be on a file system without execution
    promoteLazy(addr, size);
  }

  split(addr);
  split(addr + size);
  uint64_t a = addr;
  int now = prot;

  // One operation for neighbours with the same access: a write to a page of
  // mapPrivateFile must fault.
  auto change = [&](uint64_t to) {
    if (to > a) {
      ops.push_back({MappingOp::PROTECT, a, to - a, (uint64_t)now, -1, false,
                     nullptr, false});
    }

    a = to;
  };

  for (auto it = regions.find(addr);
       it != regions.end() && it->first < addr + size; ++it) {
    Region &r = it->second;
    const int access = r.lazy ? prot & ~(MEM_W | MEM_X) : prot;

    if (access != now) {
      change(r.start);
      now = access;
    }

    r.prot = prot;

    if (access & MEM_X)
      guarded([&] { flush(r.local, r.end - r.start); });
  }

  change(addr + size);

  for (auto it = regions.find(addr);
       it != regions.end() && it->first <= addr + size;) {
    it = std::next(join(it));
  }

  return true;
}

bool NativeCpu::unmap(uint64_t addr, uint64_t size) {
  if (size == 0)
    return true;

  // munmap does not fail. When the host does not allow the hole, the pages stay
  // mapped until something replaces them.
  const bool keep = (splits(addr) || splits(addr + size)) && !hasRoom();
  uint64_t end = addr + size;
  split(addr);
  split(end);
  forgetFileback(addr, end);
  forgetStubs(addr, end);

  for (auto it = regions.lower_bound(addr);
       it != regions.end() && it->first < end;) {
    const Region &r = it->second;

    if (!keep)
      release(it->second);
    else if (r.local && r.mem && !r.shared && !r.lazy)
      madvise(r.local, r.end - r.start, MADV_REMOVE);

    it = regions.erase(it);
  }

  if (keep)
    return true;

  ops.push_back({MappingOp::UNMAP, addr, size, 0, -1, false, nullptr, false});
  return true;
}

bool NativeCpu::discard(uint64_t addr, uint64_t size) {
  if (!covered(addr, size))
    return false;

  // a page that is still the file of the program is copied first, then freed
  // like the others
  promote(addr, size);
  split(addr);
  split(addr + size);

  // The mapping of this process and the one of the helper share the pages of
  // one memfd: freeing them here makes both read zeros.
  for (uint64_t a = addr, end = addr + size; a < end;) {
    Region *r = find(a);
    uint64_t k = std::min(end, r->end) - a;

    if (r->file || !r->local) { // the pages are the file's, or there are none
      a += k;
      continue;
    }

    if (r->lazy) {
      if (!putZeros(a, k))
        return false;

      a += k;
      continue;
    }

    if (madvise(r->local + (a - r->start), k, MADV_REMOVE) != 0)
      memset(r->local + (a - r->start), 0, k);

    a += k;
  }

  return true;
}

void NativeCpu::split(uint64_t at) {
  Region *r = find(at);

  if (r && r->start < at) {
    Region n = *r;
    n.start = at;
    n.local = r->local ? r->local + (at - r->start) : nullptr;
    n.off = r->off + (at - r->start);
    r->end = at;
    regions[at] = n;
  }
}

// Makes one region of IT and the one before it, if they are one piece of the
// same memory with the same properties.
std::map<uint64_t, NativeCpu::Region>::iterator
NativeCpu::join(std::map<uint64_t, Region>::iterator it) {
  if (it == regions.begin())
    return it;

  auto before = std::prev(it);
  Region &a = before->second, &b = it->second;
  const uint64_t n = a.end - a.start;

  if (a.end != b.start || a.prot != b.prot || a.file != b.file ||
      a.readOnly != b.readOnly || a.lazy != b.lazy || a.shared != b.shared ||
      a.mem != b.mem || !a.local || b.local != a.local + n ||
      (a.mem && b.off != a.off + n)) {
    return it;
  }

  a.end = b.end;
  a.repaired = std::max(a.repaired, b.repaired);
  regions.erase(it);
  return before;
}

void NativeCpu::release(Region &r) {
  uint64_t n = r.end - r.start;

  if (!r.local)
    return;

  if (r.mem && !r.shared && !r.lazy)
    madvise(r.local, n, MADV_REMOVE); // the memfd stays: free the pages

  munmap(r.local, n);
}

// The local mapping of R at R.local, in place of what is there.
bool NativeCpu::mapLocal(const Region &r) {
  return mmap(r.local, r.end - r.start, PROT_READ | PROT_WRITE,
              MAP_SHARED | MAP_FIXED, r.mem->fd, (off_t)r.off) != MAP_FAILED;
}

// The helper maps the memory of R.
void NativeCpu::pushMap(const Region &r) {
  ops.push_back({MappingOp::MAP_SHARED_PAGES, r.start, r.end - r.start,
                 (uint64_t)r.prot | r.off / PageSize << 8, r.mem->fd, false,
                 r.mem, r.shared});
}
} // namespace native
#endif
