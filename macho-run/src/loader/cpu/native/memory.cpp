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

#ifdef __linux__
#include "native.h"
#include "support/bus-guard.h"
#include "support/own-descriptors.h"
#include <algorithm>
#include <csignal>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/shm.h>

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

static int dupHigh(int fd) {
  LoaderFdLimit raised;
  return fcntl(fd, F_DUPFD_CLOEXEC, fdBase());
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

bool NativeCpu::mapFile(uint64_t addr, uint64_t size, int prot, const Bytes &d,
                        uint64_t off, uint64_t filesize, bool guestWrites) {
  uint64_t fp = filesize & ~(PageSize - 1);

  if (guestWrites && filesize)
    return mapInit(addr, size, prot, d.data() + off, filesize);

  if (guestWrites || !fp || size % PageSize || addr % PageSize ||
      (d.fileOff() + off) % PageSize) {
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

bool NativeCpu::mapHostFile(uint64_t addr, uint64_t size, int prot, int fd,
                            uint64_t off, bool writable) {
  return mapBacked(addr, size, prot, fd, off, 0, writable, false);
}

bool NativeCpu::mapPrivateFile(uint64_t addr, uint64_t size, int prot, int fd,
                               uint64_t off) {
  Region r;

  if (off % PageSize || !vacant(addr, size) ||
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

    if (!mapLocal(r))
      throw Fail(EXIT_INTERNAL, "cannot copy a file page of the program");

    pushMap(r);
    it = std::next(join(it));
  }

  if (it != regions.end())
    join(it);
}

bool NativeCpu::fixFault(Chan &c) {
  const int sig = (int)c.fault[0], code = (int)c.fault[1],
            access = (int)c.fault[3];
  const uint64_t addr = c.fault[2] & wmask, pc = c.regs[slots->pc];
  // so much is copied at a write to a page of a file
  const uint64_t chunk = 0x10000;
  bool ok = false;

  // Another thread can have changed the mapping since the access. An access
  // that faults again and again is an error.
  c.fixes = c.fixed[0] == pc && c.fixed[1] == addr ? c.fixes + 1 : 0;
  c.fixed[0] = pc;
  c.fixed[1] = addr;

  if (c.fixes > 8) {
    c.fixes = 0;
    return false;
  }

  if (sig == SIGBUS && code == BUS_ADRERR) {
    ok = coverTail(addr);
  } else if (sig == SIGSEGV && code == SEGV_ACCERR && access != 1) {
    // a write, or not known
    Region *r = find(addr);

    // the child of a vfork does not know that a mapping of its parent is lazy
    if (!r || !(r->prot & MEM_W)) {
      return isVforkChild() &&
             promoteInParent(addr & ~(PageSize - 1), PageSize) &&
             (r = find(addr)) && r->prot & MEM_W;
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
