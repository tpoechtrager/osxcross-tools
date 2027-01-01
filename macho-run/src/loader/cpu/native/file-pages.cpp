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

// Mappings of files in a native program, and the copies of their pages.

#ifdef __linux__
#include "native.h"
#include "support/bus-guard.h"
#include "support/own-descriptors.h"
#include <algorithm>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/shm.h>

namespace native {
static int dupHigh(int fd) {
  LoaderFdLimit raised;
  return fcntl(fd, F_DUPFD_CLOEXEC, fdBase());
}

bool NativeCpu::mapFile(uint64_t addr, uint64_t size, int prot, const Bytes &d,
                        uint64_t off, uint64_t filesize, bool guestWrites) {
  uint64_t fp = filesize & ~(PageSize - 1);

  if (guestWrites && filesize)
    return mapInit(addr, size, prot, d.data() + off, filesize);

  if (guestWrites || !fp || size % PageSize || addr % PageSize ||
      (d.fileOff() + off) % PageSize || !fileOffsetFits(d.fileOff() + off)) {
    return Memory::mapFile(addr, size, prot, d, off, filesize, guestWrites);
  }

  uint64_t end = addr + size;

  if (!vacant(addr, size))
    return false;

  uint8_t *p = hostBlock(d, off, fp, size); // only the whole pages of the file
  int ffd = p ? dupHigh(d.fd())
              : -1; // our own: the image may be gone before the helper runs
  if (ffd < 0) {
    if (p)
      munmap(p, size);

    p = nullptr;
  }

  if (!p)
    return Memory::mapFile(addr, size, prot, d, off, filesize, guestWrites);

  Region r;
  r.start = addr;
  r.end = addr + fp;
  r.prot = prot;
  r.local = p;

  Region rest; // the partial page and the zeros: a memfd

  if (size > fp) {
    rest.start = addr + fp;
    rest.end = end;
    rest.prot = prot;
    rest.local = p + fp;

    if (!allocate(rest.start, size - fp, rest.mem, rest.off) ||
        !mapLocal(rest)) {
      close(ffd);
      munmap(p, size);
      return false;
    }

    memcpy(p + fp, d.data() + off + fp, filesize - fp);
  }

  regions[addr] = r;
  ops.push_back({MappingOp::MAP_PRIVATE_PAGES, addr, fp,
                 (uint64_t)prot | (d.fileOff() + off) / PageSize << 8, ffd,
                 true, nullptr, false});

  if (size > fp) {
    regions[rest.start] = rest;
    pushMap(rest);
  }

  fileback[addr] = addr + fp;
  return true;
}

// A 32-bit helper (arm, i386) calls mmap2, which takes the page number in 32
// bits.
bool NativeCpu::fileOffsetFits(uint64_t off) const {
  return slots->wsize == 8 || off / PageSize <= 0xffffffffull;
}

bool NativeCpu::mapHostFile(uint64_t addr, uint64_t size, int prot, int fd,
                            uint64_t off, bool writable) {
  return mapBacked(addr, size, prot, fd, off, 0, writable, false);
}

bool NativeCpu::mapPrivateFile(uint64_t addr, uint64_t size, int prot, int fd,
                               uint64_t off) {
  Region r;

  if (off % PageSize || !fileOffsetFits(off) || !vacant(addr, size) ||
      !allocate(addr, size, r.mem, r.off))
    return false;

  void *p = mmap(nullptr, size, PROT_READ, MAP_PRIVATE | MAP_NORESERVE, fd,
                 (off_t)off);

  if (p == MAP_FAILED)
    return false;

  watchBusErrors();
  r.start = addr;
  r.end = addr + size;
  r.prot = prot;
  r.lazy = true;
  r.local = (uint8_t *)p;
  regions[addr] = r;
  // The program's own descriptor, as in mapBacked.
  ops.push_back({MappingOp::MAP_PRIVATE_PAGES, addr, size,
                 (uint64_t)(prot & ~MEM_W) | off / PageSize << 8, fd, false,
                 nullptr, false});
  return true;
}

bool NativeCpu::mapShm(uint64_t addr, uint64_t size, int prot, int shmid,
                       uint64_t shmbytes, bool readOnly) {
  return mapBacked(addr, size, prot, shmid, 0, shmbytes, !readOnly, true);
}

// FD: the file, or with SHM the id of a System V segment of SHMBYTES bytes.
bool NativeCpu::mapBacked(uint64_t addr, uint64_t size, int prot, int fd,
                          uint64_t off, uint64_t shmbytes, bool writable,
                          bool shm) {
  // The pages of a file behind its end belong to the mapping: they show the
  // file when it grows.
  uint64_t end = addr + size,
           fb =
               shm ? std::min(size, (shmbytes + PageSize - 1) & ~(PageSize - 1))
                   : size;

  if (off % PageSize || !vacant(addr, size))
    return false;

  void *m = mmap(nullptr, size, PROT_READ | PROT_WRITE,
                 MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (m == MAP_FAILED)
    return false;

  uint8_t *p = (uint8_t *)m;
  // The helper gets the program's own descriptor. A duplicate of ours would
  // have to be closed again, which drops the fcntl locks of the process on the
  // file. The program cannot close FD before the operation is sent, at the end
  // of this call, because the loader lock is held until then.
  int ffd = shm ? -1 : fd;
  Region rest; // the pages after the end of the segment: a memfd
  bool ok;

  // attached writable here when permitted, so that a system call that fills a
  // buffer cannot fault
  if (shm) {
    ok = shmat(fd, p, SHM_REMAP) == p ||
         (!writable && shmat(fd, p, SHM_REMAP | SHM_RDONLY) == p);
  } else {
    watchBusErrors();
    ok = ffd >= 0 && mmap(p, fb, PROT_READ | (writable ? PROT_WRITE : 0),
                          MAP_SHARED | MAP_FIXED, fd, (off_t)off) != MAP_FAILED;
  }

  if (ok && size > fb) {
    rest.start = addr + fb;
    rest.end = end;
    rest.prot = prot;
    rest.local = p + fb;
    ok = allocate(rest.start, size - fb, rest.mem, rest.off) && mapLocal(rest);
  }

  if (!ok) {
    munmap(p, size);
    return false;
  }

  if (fb) {
    Region r;
    r.start = addr;
    r.end = addr + fb;
    r.prot = prot;
    r.local = p;
    r.file = true;
    r.readOnly = !shm && !writable;
    regions[addr] = r;
    if (shm) {
      ops.push_back({MappingOp::MAP_SHM, addr, fb,
                     (uint64_t)prot | (uint64_t)fd << 8, -1, false, nullptr,
                     false});
    } else {
      ops.push_back({MappingOp::MAP_SHARED_PAGES, addr, fb,
                     (uint64_t)prot | off / PageSize << 8, ffd, false, nullptr,
                     false});
    }
  }

  if (size > fb) {
    regions[addr + fb] = rest;
    pushMap(rest);
  }

  return true;
}

void NativeCpu::forgetFileback(uint64_t a, uint64_t e) {
  std::vector<std::pair<uint64_t, uint64_t>> hit;
  auto it = fileback.upper_bound(a);

  if (it != fileback.begin())
    --it;

  for (; it != fileback.end() && it->first < e;) {
    if (it->second > a) {
      hit.push_back(*it);
      it = fileback.erase(it);
    } else {
      ++it;
    }
  }

  for (auto &h : hit) {
    if (h.first < a)
      fileback[h.first] = a;

    if (h.second > e)
      fileback[e] = h.second;
  }
}

void NativeCpu::promote(uint64_t addr, uint64_t n) {
  if (fileback.empty() || !n)
    return;

  uint64_t a = addr & ~(PageSize - 1),
           e = (addr + n + PageSize - 1) & ~(PageSize - 1);
  std::vector<std::pair<uint64_t, uint64_t>> hits;
  auto it = fileback.upper_bound(a);

  if (it != fileback.begin())
    --it;

  for (; it != fileback.end() && it->first < e; ++it)
    if (it->second > a)
      hits.push_back({std::max(it->first, a), std::min(it->second, e)});

  if (!hits.empty() && isVforkChild() && promoteInParent(a, e - a))
    return;

  for (auto &h : hits) {
    forgetFileback(h.first, h.second);
    split(h.first);
    split(h.second);

    for (auto rt = regions.find(h.first);
         rt != regions.end() && rt->first < h.second; ++rt) {
      Region &r = rt->second;
      uint64_t k = r.end - r.start;
      void *t = MAP_FAILED;

      if (allocate(r.start, k, r.mem, r.off)) {
        t = mmap(nullptr, k, PROT_READ | PROT_WRITE, MAP_SHARED, r.mem->fd,
                 (off_t)r.off);
      }

      if (t == MAP_FAILED)
        throw Fail(EXIT_INTERNAL, "cannot copy a file page of the program");

      memcpy(t, r.local, k);
      munmap(t, k);

      if (!mapLocal(r))
        throw Fail(EXIT_INTERNAL, "cannot copy a file page of the program");

      pushMap(r);
    }
  }
}

void NativeCpu::promoteLazy(uint64_t addr, uint64_t n) {
  const uint64_t a = addr & ~(PageSize - 1),
                 e = (addr + n + PageSize - 1) & ~(PageSize - 1);
  bool any = false;

  for (auto it = regions.upper_bound(a); it != regions.begin() && !any;) {
    --it;
    any = it->second.lazy && it->second.start < e && it->second.end > a;

    if (it->second.end <= a)
      break;
  }

  for (auto it = regions.lower_bound(a);
       it != regions.end() && it->first < e && !any; ++it) {
    any = it->second.lazy;
  }

  if (!any || !n)
    return;

  // The memory belongs to the parent of a vfork, whose loader has to know which
  // pages are copied.
  if (isVforkChild() && promoteInParent(a, e - a))
    return;

  split(a);
  split(e);
  auto it = regions.lower_bound(a);

  while (it != regions.end() && it->first < e) {
    if (!it->second.lazy) {
      ++it;
      continue;
    }

    const uint64_t k = it->second.end - it->second.start;
    uint64_t done = k;
    void *t = mmap(nullptr, k, PROT_READ | PROT_WRITE, MAP_SHARED,
                   it->second.mem->fd, (off_t)it->second.off);

    if (t == MAP_FAILED)
      throw Fail(EXIT_INTERNAL, "cannot copy a file page of the program");

    if (!guardedCopy(t, it->second.local, k)) { // the file ends in it
      for (done = 0; done < k && guardedCopy((uint8_t *)t + done,
                                             it->second.local + done, PageSize);
           done += PageSize) {
      }
    }

    munmap(t, k);

    if (!done) {
      ++it;
      continue;
    }

    split(it->first + done);
    Region &r = it->second;
    r.lazy = false;
    r.repaired = ++repairs;

    if (!mapLocal(r))
      throw Fail(EXIT_INTERNAL, "cannot copy a file page of the program");

    pushMap(r);
    it = std::next(join(it));
  }

  if (it != regions.end())
    join(it);
}

bool NativeCpu::fixFault(Channel &c) {
  const int sig = (int)c.fault[0], code = (int)c.fault[1],
            access = (int)c.fault[3];
  const uint64_t addr = c.fault[2] & wordMask, pc = c.regs[slots->pc];
  // so much is copied at a write to a page of a file
  const uint64_t chunk = 0x10000;
  bool ok = false;

  // Another thread can have changed the mapping since the access. An access
  // that faults again and again without a page to copy is an error.
  const uint64_t seen = c.seenRepairs;
  c.seenRepairs = repairs;
  c.fixes = c.fixed[0] == pc && c.fixed[1] == addr ? c.fixes + 1 : 0;
  c.fixed[0] = pc;
  c.fixed[1] = addr;

  if (c.fixes > 8) {
    c.fixes = 0;
    return false;
  }

  // c.fixes starts anew after a real change here, by this thread or another
  // one since the last fault: a later mapping at the address takes the same
  // repair again.
  if (sig == SIGBUS && code == BUS_ADRERR) {
    ok = coverTail(addr);
  } else if (sig == SIGSEGV && code == SEGV_ACCERR &&
             (access == 0 || access == 2)) {
    // a write, or not known
    Region *r = find(addr);

    // the child of a vfork does not know that a mapping of its parent is lazy
    if (!r || !(r->prot & MEM_W)) {
      ok = isVforkChild() &&
           promoteInParent(addr & ~(PageSize - 1), PageSize) &&
           (r = find(addr)) && r->prot & MEM_W;

      if (ok)
        c.fixes = 0;

      return ok;
    }

    if (r->lazy) {
      const uint64_t a = std::max(r->start, addr & ~(chunk - 1)),
                     e = std::min(r->end, (addr & ~(chunk - 1)) + chunk);

      if (!fileHas(r->local + (addr - r->start)))
        coverTail(addr);

      promoteLazy(a, e - a);
      r = find(addr);
      ok = r && !r->lazy;
    } else {
      ok = true;
    }
  }

  if (const Region *r = ok ? find(addr) : nullptr) {
    if (r->repaired > seen)
      c.fixes = 0;
  }

  // Another thread has made the change: the helper applies operations in their
  // order, so this one waits for that.
  if (ok && real && ops.empty()) {
    const Region *r = find(addr);
    const int access = r->lazy ? r->prot & ~(MEM_W | MEM_X) : r->prot;
    ops.push_back({MappingOp::PROTECT, addr & ~(PageSize - 1), PageSize,
                   (uint64_t)access, -1, false, nullptr, false});
  }

  return ok;
}

bool NativeCpu::fileHasPage(uint64_t addr) {
  const Region *r = find(addr);
  return r && r->local && fileHas(r->local + (addr - r->start));
}

bool NativeCpu::putZeros(uint64_t addr, uint64_t size) {
  split(addr);
  split(addr + size);

  for (auto it = regions.find(addr);
       it != regions.end() && it->first < addr + size; ++it) {
    Region r = it->second;

    if (!r.lazy && !allocate(r.start, r.end - r.start, r.mem, r.off))
      return false;

    r.lazy = r.file = r.readOnly = false;
    r.repaired = ++repairs;

    if (!mapLocal(r))
      return false;

    it->second = r;
    pushMap(r);
  }

  return true;
}

bool NativeCpu::showFile(uint64_t addr, uint64_t size) {
  split(addr);
  split(addr + size);
  Region *before = find(addr - 1), *r = find(addr);

  if (!before || !before->file || !r || r->end != addr + size ||
      !showFileAgain(r->local, size,
                     PROT_READ | (before->readOnly ? 0 : PROT_WRITE))) {
    return false;
  }

  r->file = true;
  r->readOnly = before->readOnly;
  r->mem = nullptr;
  ops.push_back(
      {MappingOp::FILE_AGAIN, addr, size, 0, -1, false, nullptr, false});

  if (r->prot != before->prot) {
    ops.push_back({MappingOp::PROTECT, addr, size, (uint64_t)r->prot, -1, false,
                   nullptr, false});
  }

  return true;
}
} // namespace native
#endif
