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

// The memory of a program under dynarmic: one reservation of the host, and its
// regions.
#include "dynarmic.h"
#include "support/bus-guard.h"
#include "support/own-descriptors.h"
#include <cstring>
#include <fcntl.h>
#include <iterator>
#include <sys/shm.h>
#include <unistd.h>

namespace dynarmic {
// A region that contains ADDR starts there from now on.
void DynarmicCpu::split(uint64_t addr) {
  auto it = find(addr);

  if (it != regions.end() && it->first < addr) {
    const Region upper = it->second;
    regions[it->first].end = addr;
    regions[addr] = upper;
  }

  lastFound = regions.end();
}

// The region that starts at ADDR becomes a part of the one before it, when the
// two have the same properties.
void DynarmicCpu::join(uint64_t addr) {
  auto it = regions.find(addr);

  if (it != regions.end() && it != regions.begin()) {
    Region &b = std::prev(it)->second;
    const Region &r = it->second;

    if (b.end == addr && b.prot == r.prot && b.shared == r.shared &&
        b.readOnly == r.readOnly && b.anonymous == r.anonymous &&
        b.file == r.file) {
      b.end = r.end;
      regions.erase(it);
    }
  }

  lastFound = regions.end();
}

// A region starts before ADDR and goes on behind it.
bool DynarmicCpu::splits(uint64_t addr) const {
  auto it = find(addr);
  return it != regions.end() && it->first < addr;
}

// The host allows the two mappings more that a change of the regions can need,
// and the loader still gets memory for itself. A hole between two regions is a
// mapping of the reservation.
bool DynarmicCpu::hasRoom() {
  const size_t limit = hostMappings() - 500;
  hostCount += 2;

  if (regions.size() < 1000 || (fullSize && regions.size() + 100 > fullSize))
    return regions.size() < 1000;

  fullSize = 0;

  if (hostCount >= limit) {
    uint64_t end = 0;
    hostCount = 2;

    for (auto &r : regions) {
      hostCount += r.first == end ? 1 : 2;
      end = r.second.end;
    }

    fullSize = hostCount >= limit ? regions.size() : 0;
  }

  return !fullSize;
}

bool DynarmicCpu::place(uint64_t addr, uint64_t size, int prot, int flags,
                        Region r) {
  if (!size || addr % PageSize || size % PageSize || addr > ArenaSize ||
      size > ArenaSize - addr) {
    return false;
  }

  auto next = regions.lower_bound(addr);

  if ((next != regions.end() && next->first < addr + size) ||
      find(addr) != regions.end()) {
    return false;
  }

  if (!hasRoom()) {
    tooManyMappings();
    return false;
  }

  if (prot == MEM_X)
    openMemory();

  {
    Changing c(*this);

    if (mmap(base + addr, size, hostProt(prot), flags | MAP_FIXED, -1, 0) ==
        MAP_FAILED) {
      return false;
    }

    r.end = addr + size;
    r.prot = prot;
    regions[addr] = r;
  }

  // A block that ran into the unmapped page ends with a fault there.
  if (prot & MEM_X)
    codeChanged(addr, size);

  return true;
}

bool DynarmicCpu::map(uint64_t addr, uint64_t size, int prot) {
  return place(addr, size, prot, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE,
               {.anonymous = true});
}

bool DynarmicCpu::mapShared(uint64_t addr, uint64_t size, int prot) {
  return place(addr, size, prot, MAP_SHARED | MAP_ANONYMOUS | MAP_NORESERVE,
               {.shared = true});
}

bool DynarmicCpu::mapFile(uint64_t addr, uint64_t size, int prot,
                          const Bytes &d, uint64_t off, uint64_t filesize,
                          bool guestWrites) {
  const uint64_t fileOffset = d.fileOff() + off;

  if (!d.mapped() || filesize > size || off + filesize > d.size() ||
      fileOffset % PageSize) {
    return Memory::mapFile(addr, size, prot, d, off, filesize, guestWrites);
  }

  if (!place(addr, size, MEM_R | MEM_W,
             MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, {})) {
    return false;
  }

  // A mapping of a part of a page would show the file behind FILESIZE.
  const uint64_t whole = filesize & ~(PageSize - 1);

  if (whole &&
      mmap(base + addr, whole, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_FIXED,
           d.fd(), (off_t)fileOffset) == MAP_FAILED) {
    unmap(addr, size);
    return false;
  }

  memcpy(base + addr + whole, d.data() + off + whole, filesize - whole);
  return protect(addr, size, prot);
}

bool DynarmicCpu::mapHostFile(uint64_t addr, uint64_t size, int prot, int fd,
                              uint64_t off, bool writable) {
  if (off % PageSize ||
      !place(addr, size, prot, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE,
             {.shared = true, .readOnly = !writable, .file = true})) {
    return false;
  }

  if (mmap(base + addr, size, hostProt(prot), MAP_SHARED | MAP_FIXED, fd,
           (off_t)off) == MAP_FAILED) {
    unmap(addr, size);
    return false;
  }

  return true;
}

bool DynarmicCpu::mapPrivateFile(uint64_t addr, uint64_t size, int prot, int fd,
                                 uint64_t off) {
  if (off % PageSize ||
      !place(addr, size, prot, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE,
             {.file = true})) {
    return false;
  }

  if (mmap(base + addr, size, hostProt(prot),
           MAP_PRIVATE | MAP_FIXED | MAP_NORESERVE, fd,
           (off_t)off) == MAP_FAILED) {
    unmap(addr, size);
    return false;
  }

  return true;
}

// What other threads write to these pages at the same time can get lost.
void DynarmicCpu::keepContents(uint64_t addr, uint64_t size) {
  for (auto it = find(addr); it != regions.end() && it->first < addr + size;
       ++it) {
    const Region &r = it->second;

    if (r.file && !r.shared && hostProt(r.prot)) {
      const uint64_t s = std::max(addr, it->first),
                     e = std::min(addr + size, r.end);
      copyInPlace(base + s, e - s, hostProt(r.prot));
    }
  }
}

// A caller reads or writes the page anyway, so it is readable.
bool DynarmicCpu::fileHasPage(uint64_t addr) {
  auto it = find(addr);
  return it != regions.end() && it->second.file && fileHas(base + addr);
}

bool DynarmicCpu::putZeros(uint64_t addr, uint64_t size) {
  return mmap(base + addr, size, hostProt(find(addr)->second.prot),
              MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) != MAP_FAILED;
}

bool DynarmicCpu::showFile(uint64_t addr, uint64_t size) {
  return showFileAgain(base + addr, size, hostProt(find(addr)->second.prot));
}

bool DynarmicCpu::mapShm(uint64_t addr, uint64_t size, int prot, int shmid,
                         uint64_t shmbytes, bool readOnly) {
  if (shmbytes > size ||
      !place(addr, size, prot, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE,
             {.shared = true, .readOnly = readOnly})) {
    return false;
  }

  if (shmat(shmid, base + addr, SHM_REMAP | (readOnly ? SHM_RDONLY : 0)) ==
          (void *)-1 ||
      mprotect(base + addr, size, hostProt(prot)) != 0) {
    unmap(addr, size);
    return false;
  }

  return true;
}

bool DynarmicCpu::isShared(uint64_t addr) const {
  auto it = find(addr);
  return it != regions.end() && it->second.shared;
}

bool DynarmicCpu::protect(uint64_t addr, uint64_t size, int prot) {
  if (!coveredPages(addr, size))
    return false;

  if ((splits(addr) || splits(addr + size)) && !hasRoom()) {
    tooManyMappings();
    return false;
  }

  if (prot == MEM_X)
    openMemory();

  bool ok, changed = prot & MEM_X;

  {
    Changing c(*this);
    split(addr);
    split(addr + size);

    for (auto it = regions.find(addr);
         it != regions.end() && it->first < addr + size; ++it) {
      changed = changed || it->second.prot & MEM_X;
      it->second.prot = prot;
    }

    ok = mprotect(base + addr, size, hostProt(prot)) == 0;

    for (auto it = regions.find(addr);
         it != regions.end() && it->first <= addr + size;) {
      const uint64_t start = it->first;
      ++it;
      join(start);
    }
  }

  // After the change: another thread may translate the old code until then, and
  // the translation has to go.
  if (changed)
    codeChanged(addr, size);

  return ok;
}

bool DynarmicCpu::unmap(uint64_t addr, uint64_t size) {
  if (!coveredPages(addr, size))
    return false;

  bool ok = true, changed = false;
  // munmap does not fail. When the host does not allow the hole, the pages stay
  // until something replaces them.
  const bool keep = (splits(addr) || splits(addr + size)) && !hasRoom();

  {
    Changing c(*this);
    split(addr);
    split(addr + size);

    for (auto it = regions.find(addr);
         it != regions.end() && it->first < addr + size;) {
      changed = changed || it->second.prot & MEM_X;
      it = regions.erase(it);
    }

    lastFound = regions.end();
    // This also detaches a System V segment.
    ok = keep || mmap(base + addr, size, PROT_NONE,
                      MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED,
                      -1, 0) != MAP_FAILED;
  }

  if (changed)
    codeChanged(addr, size);

  return ok;
}

// The kernel lets a process write to its own memory through this file whatever
// the protection of the page is. The child of a fork has to open its own.
void DynarmicCpu::openMemory() {
  if (real && memFd < 0) {
    LoaderFdLimit raised;
    memFd = loaderFd(open("/proc/self/mem", O_RDWR | O_CLOEXEC));
  }
}

bool DynarmicCpu::forced(uint64_t addr, void *buf, size_t n, bool write) const {
  const off_t at = (off_t)(uintptr_t)(base + addr);
  return memFd >= 0 && (write ? pwrite(memFd, buf, n, at)
                              : pread(memFd, buf, n, at)) == (ssize_t)n;
}

// The loader ignores the protection of the program. FN(host address, bytes
// done, bytes) copies a part.
template <class F>
bool DynarmicCpu::copy(uint64_t addr, size_t n, bool write, F fn) {
  if (!allowed(addr, n, 0))
    return false;

  for (uint64_t a = addr; write && a < addr + n; a = find(a)->second.end)
    if (find(a)->second.readOnly)
      return false;

  for (size_t done = 0; done < n;) {
    const uint64_t a = addr + done;
    const Region r = find(a)->second;
    const size_t k = (size_t)std::min<uint64_t>(n - done, r.end - a);
    const int have = hostProt(r.prot),
              need = write ? PROT_READ | PROT_WRITE : PROT_READ;
    const uint64_t lo = a & ~(PageSize - 1), hi = roundup(a + k, PageSize);
    const bool lift = (have & need) != need;

    if (lift && threadsRun()) { // the other threads must not get the access
      std::vector<uint8_t> part(k);
      openMemory();

      if (write)
        fn(part.data(), done, k);

      if (forced(a, part.data(), k, write)) {
        if (!write)
          fn(part.data(), done, k);

        if (write && r.prot & MEM_X)
          codeChanged(a, k);

        done += k;
        continue;
      }
    }

    if (lift && mprotect(base + lo, hi - lo, need) != 0)
      return false;

    auto part = [&] { return guarded([&] { fn(base + a, done, k); }); };
    bool ok = true;

    if (r.file)
      ok = part() || (coverRange(a, k) && part());
    else
      fn(base + a, done, k);

    if (lift)
      mprotect(base + lo, hi - lo, have);

    if (!ok)
      return false;

    if (write && r.prot & MEM_X)
      codeChanged(a, k);

    done += k;
  }

  return true;
}

bool DynarmicCpu::read(uint64_t addr, void *buf, size_t n) {
  return copy(addr, n, false, [&](uint8_t *p, size_t done, size_t k) {
    memcpy((uint8_t *)buf + done, p, k);
  });
}

bool DynarmicCpu::write(uint64_t addr, const void *buf, size_t n) {
  return copy(addr, n, true, [&](uint8_t *p, size_t done, size_t k) {
    memcpy(p, (const uint8_t *)buf + done, k);
  });
}

uint8_t *DynarmicCpu::hostPtr(uint64_t addr, size_t n, bool write) {
  if (!allowed(addr, n, write ? MEM_W : MEM_R | MEM_W))
    return nullptr;

  if (n && find(addr + n - 1)->second.file && !fileHas(base + addr + n - 1))
    coverTail(addr + n - 1);

  return base + addr;
}

bool DynarmicCpu::discard(uint64_t addr, uint64_t size) {
  if (!coveredPages(addr, size))
    return false;

  for (auto it = find(addr); it != regions.end() && it->first < addr + size;
       ++it) {
    if (!it->second.anonymous)
      return Memory::discard(addr, size);
  }

  return madvise(base + addr, size, MADV_DONTNEED) == 0;
}

bool DynarmicCpu::region(uint64_t addr, uint64_t *start, uint64_t *end,
                         int *prot) {
  auto it = find(addr);

  if (it == regions.end() && (it = regions.upper_bound(addr)) == regions.end())
    return false;

  *start = it->first;
  *end = it->second.end;
  *prot = it->second.prot;
  return true;
}

void DynarmicCpu::codeChanged(uint64_t addr, uint64_t size) {
  if (addr + size <= addr)
    return;

  if (cache)
    cache->codeChanged(addr, size);

  // How a ldp or stp is translated depends on the barrier next to it
  // (isAtomicPair), which its block does not contain.
  const uint64_t from = addr < 4 ? 0 : addr - 4,
                 length = addr + size + 4 - from;

  if (code)
    A64::Jit::InvalidateCacheRange(*code, from, length);
  else if (mainThread.theJit)
    mainThread.theJit->InvalidateCacheRange(from, length);
}

void DynarmicCpu::imageLoaded(uint64_t addr, uint64_t size) {
  if (cache && allowed(addr, size, MEM_R))
    cache->imageLoaded(addr, addr + size, base + addr);
}
} // namespace dynarmic
