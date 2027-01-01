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

// UnicornCpu: making the mappings, the access of the loader to them and the
// SIGBUS of a mapped file that has been cut.
#include "unicorn.h"
#include <algorithm>
#include <cstring>
#include <sys/mman.h>
#include <sys/shm.h>
#include "support/bus-guard.h"

#ifndef MAP_NORESERVE // FreeBSD reserves no swap for anonymous memory
#define MAP_NORESERVE 0
#endif

namespace {

UnicornCpu *busCpu; // whose files the handler of SIGBUS looks at

} // namespace

bool UnicornCpu::aligned(uint64_t addr, uint64_t size) {
  return size && addr % 4096 == 0 && size % 4096 == 0 && addr + size > addr &&
         (uint64_t)(size_t)size == size;
}

bool UnicornCpu::map(uint64_t addr, uint64_t size, int prot) {
  if (!aligned(addr, size))
    return false;

  // A mapping of many TiB (the shadow memory of ThreadSanitizer) is made in
  // parts: the host has the space for it, but not always in one piece, as the
  // random addresses of the loader's own memory split the space.
  const uint64_t part = 1ull << 40;

  if (size > part) {
    for (uint64_t done = 0; done < size; done += part)
      if (!map(addr + done, std::min(part, size - done), prot)) {
        if (done)
          unmap(addr, done);

        return false;
      }

    return true;
  }

  void *p = mmap(nullptr, size, PROT_READ | PROT_WRITE,
                 MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);

  if (p == MAP_FAILED)
    return false;

  if (!addRange(
          addr, size,
          {addr + size, prot, (uint8_t *)p, false, false, false, true, 0})) {
    munmap(p, size);
    return false;
  }

  return true;
}

bool UnicornCpu::discard(uint64_t addr, uint64_t size) {
  if (!covered(addr, size))
    return false;

  const uint64_t e = addr + size;

  for (auto it = rangeAt(addr); it != ranges.end() && it->first < e; ++it) {
    const uint64_t s = std::max(addr, it->first),
                   t = std::min(e, it->second.end);
    uint8_t *p = it->second.p + (s - it->first);

    if (!it->second.plain) {
      if (!Memory::discard(s, t - s))
        return false;
    } else {
      if (!discardHost(p, t - s))
        return false;

      changed(it, s, t);
    }
  }

  return true;
}

bool UnicornCpu::discardHost(uint8_t *p, uint64_t n) {
  const uintptr_t mask = (uintptr_t)hostPage() - 1, a = (uintptr_t)p,
                  e = a + (uintptr_t)n;
  const uintptr_t lo = (a + mask) & ~mask, hi = e & ~mask;

  if (lo >= hi) {
    memset(p, 0, (size_t)n);
    return true;
  }

  memset(p, 0, lo - a);
  memset((void *)hi, 0, e - hi);
#ifdef __linux__
  return madvise((void *)lo, hi - lo, MADV_DONTNEED) == 0;
#else
  // MADV_DONTNEED of other hosts keeps the contents.
  return mmap((void *)lo, hi - lo, PROT_READ | PROT_WRITE,
              MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED, -1,
              0) != MAP_FAILED;
#endif
}

bool UnicornCpu::mapHostFile(uint64_t addr, uint64_t size, int prot, int fd,
                             uint64_t off, bool writable) {
  // Also shared for a file that is not open for writing: macOS does not show
  // later writes of the file in a private mapping. The program cannot make it
  // writable, and write() and hostPtr() refuse the range.
  return mapDescriptor(
      addr, size, fd, off, writable ? PROT_READ | PROT_WRITE : PROT_READ,
      MAP_SHARED,
      {addr + size, prot, nullptr, true, !writable, false, false, 0});
}

bool UnicornCpu::mapPrivateFile(uint64_t addr, uint64_t size, int prot, int fd,
                                uint64_t off) {
  return mapDescriptor(
      addr, size, fd, off, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_NORESERVE,
      {addr + size, prot, nullptr, false, false, false, false, 0});
}

bool UnicornCpu::mapDescriptor(uint64_t addr, uint64_t size, int fd,
                               uint64_t off, int hostProt, int flags, Range r) {
  // The host maps from the host page that holds OFF; the program gets the
  // pointer inside of it.
  const uint64_t hp = hostPage(), delta = off % hp;

  if (!aligned(addr, size) || off % 4096)
    return false;

  const uint64_t len = roundup(delta + size, hp);
  void *m = mmap(nullptr, len, hostProt, flags, fd, (off_t)(off - delta));

  if (m == MAP_FAILED)
    return false;

  busCpu = this;
  watchBusErrors(onBusError);
  r.p = (uint8_t *)m + delta;
  r.file = ++fileCount;

  if (!addRange(addr, size, r)) {
    munmap(m, len);
    return false;
  }

  return true;
}

bool UnicornCpu::isShared(uint64_t addr) const {
  auto it = rangeAt(addr);
  return it != ranges.end() && it->second.shared;
}

bool UnicornCpu::mapShared(uint64_t addr, uint64_t size, int prot) {
  if (!aligned(addr, size))
    return false;

  void *p = mmap(nullptr, size, PROT_READ | PROT_WRITE,
                 MAP_SHARED | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);

  if (p == MAP_FAILED)
    return false;

  if (!addRange(
          addr, size,
          {addr + size, prot, (uint8_t *)p, true, false, false, false, 0})) {
    munmap(p, size);
    return false;
  }

  return true;
}

bool UnicornCpu::mapShm(uint64_t addr, uint64_t size, int prot, int shmid,
                        uint64_t shmbytes, bool readOnly) {
  const uint64_t hp = hostPage(), len = roundup(size, hp);

  if (!aligned(addr, size) || shmbytes > size)
    return false;

  void *p = mmap(nullptr, len, PROT_READ | PROT_WRITE,
                 MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

  if (p == MAP_FAILED)
    return false;

  // Attached writable when permitted, even for a read-only attachment: the
  // program's protection is Unicorn's.
#ifdef SHM_REMAP
  int flags = SHM_REMAP;
#else
  munmap(p, roundup(shmbytes, hp)); // macOS: shmat does not replace a mapping
  int flags = 0;
#endif
  void *q = shmat(shmid, p, flags);

  if (q == (void *)-1 && readOnly)
    q = shmat(shmid, p, flags | SHM_RDONLY);

  if (q != p || !addRange(addr, size,
                          {addr + size, prot, (uint8_t *)p, true, false, true,
                           false, 0})) {
    munmap(p, len);
    return false;
  }

  return true;
}

bool UnicornCpu::mapFile(uint64_t addr, uint64_t size, int prot, const Bytes &d,
                         uint64_t off, uint64_t filesize, bool guestWrites) {
  uint8_t *p =
      aligned(addr, size) ? hostBlock(d, off, filesize, size) : nullptr;

  if (!p)
    return Memory::mapFile(addr, size, prot, d, off, filesize, guestWrites);

  if (!addRange(addr, size,
                {addr + size, prot, p, false, false, false, false, 0})) {
    munmap(p, size);
    return false;
  }

  return true;
}

uint8_t *UnicornCpu::hostPtr(uint64_t addr, size_t n, bool write) {
  auto it = rangeAt(addr);

  if (it == ranges.end() || n > it->second.end - addr ||
      (write && (it->second.readOnly || it->second.prot & MEM_X))) {
    return nullptr;
  }

  uint8_t *p = it->second.p + (addr - it->first);

  if (it->second.file && n && !fileHas(p + n - 1))
    coverTail(addr + n - 1);

  return p;
}

bool UnicornCpu::read(uint64_t addr, void *buf, size_t n) {
  if (!covered(addr, n))
    return false;

  for (uint8_t *out = (uint8_t *)buf; n;) {
    auto it = rangeAt(addr);
    const size_t k = (size_t)std::min<uint64_t>(n, it->second.end - addr);
    uint8_t *p = it->second.p + (addr - it->first);

    if (!it->second.file)
      memcpy(out, p, k);
    else if (!copyFile(addr, p, out, k, false))
      return false;

    out += k;
    addr += k;
    n -= k;
  }

  return true;
}

bool UnicornCpu::write(uint64_t addr, const void *buf, size_t n) {
  if (!covered(addr, n))
    return false;

  for (auto it = rangeAt(addr); n && it != ranges.end() && it->first < addr + n;
       ++it) {
    if (it->second.readOnly)
      return false;
  }

  for (const uint8_t *in = (const uint8_t *)buf; n;) {
    auto it = rangeAt(addr);
    const size_t k = (size_t)std::min<uint64_t>(n, it->second.end - addr);
    uint8_t *p = it->second.p + (addr - it->first);

    if (!it->second.file)
      memcpy(p, in, k);
    else if (!copyFile(addr, p, (void *)in, k, true))
      return false;

    changed(it, addr, addr + k);
    in += k;
    addr += k;
    n -= k;
  }

  return true;
}

void UnicornCpu::keepContents(uint64_t addr, uint64_t size) {
  for (auto it = rangeAt(addr); it != ranges.end() && it->first < addr + size;
       ++it) {
    const Range &r = it->second;

    if (r.file && !r.shared) {
      const uint64_t s = std::max(addr, it->first),
                     e = std::min(addr + size, r.end);
      copyInPlace(r.p + (s - it->first), e - s, PROT_READ | PROT_WRITE);
    }
  }
}

void UnicornCpu::writeAuthPointers(const std::vector<AuthPointer> &pointers) {
  if (!signer) {
    Memory::writeAuthPointers(pointers);
    return;
  }

  const std::vector<uint64_t> values = signer->sign(pointers);

  for (size_t i = 0; i < pointers.size(); i++)
    if (uint8_t *p = hostPtr(pointers[i].addr, 8, true))
      memcpy(p, &values[i], 8);
    else
      writeWord(pointers[i].addr, values[i], 8);
}

bool UnicornCpu::fileHasPage(uint64_t addr) {
  auto it = rangeAt(addr);
  return it != ranges.end() && it->second.file &&
         fileHas(it->second.p + (addr - it->first));
}

bool UnicornCpu::putZeros(uint64_t addr, uint64_t size) {
  uint8_t *p = rangeAt(addr)->second.p + (addr - rangeAt(addr)->first);
  return (uintptr_t)p % hostPage() == 0 && covered(addr, size) &&
         mmap(p, size, PROT_READ | PROT_WRITE,
              MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) != MAP_FAILED;
}

bool UnicornCpu::showFile(uint64_t addr, uint64_t size) {
  auto it = rangeAt(addr);
  return showFileAgain(it->second.p + (addr - it->first), size,
                       it->second.readOnly ? PROT_READ
                                           : PROT_READ | PROT_WRITE);
}

bool UnicornCpu::onBusError(void *address) {
  return busCpu->busError((uint8_t *)address);
}

bool UnicornCpu::busError(uint8_t *p) {
#ifdef __linux__
  for (auto &r : ranges) {
    if (!r.second.file || p < r.second.p ||
        p >= r.second.p + (r.second.end - r.first)) {
      continue;
    }

    const uint64_t addr = r.first + (uint64_t)(p - r.second.p), hp = hostPage();

    if (coverTail(addr))
      return true;

    if (lostCount == sizeof lostPages / sizeof lostPages[0])
      return false;

    auto &l = lostPages[lostCount];
    l.zeros = p - (uintptr_t)p % hp;
    l.file = mmap(nullptr, hp, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

    if (l.file == MAP_FAILED ||
        mremap(l.zeros, hp, hp, MREMAP_MAYMOVE | MREMAP_FIXED, l.file) ==
            MAP_FAILED ||
        mmap(l.zeros, hp, PROT_READ | PROT_WRITE,
             MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == MAP_FAILED) {
      return false;
    }

    if (!lostCount++)
      lostAddr = addr;

    ucf->emu_stop(uc);
    return true;
  }
#endif
  return false;
}

void UnicornCpu::showLostPages() {
#ifdef __linux__
  for (; lostCount; lostCount--) {
    auto &l = lostPages[lostCount - 1];
    mremap(l.file, hostPage(), hostPage(), MREMAP_MAYMOVE | MREMAP_FIXED,
           l.zeros);
  }
#endif
}
