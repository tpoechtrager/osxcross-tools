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

#include "cpu/memory.h"
#include "support/bus-guard.h"
#include "support/path.h"

uint64_t stackSize = 0x800000;

void Memory::mmapOrDie(uint64_t addr, uint64_t size, int prot) {
  if (!map(addr, size, prot)) {
    throw Fail(EXIT_INTERNAL,
               fmt("internal error: cannot map 0x%llx bytes at 0x%llx",
                   (unsigned long long)size, (unsigned long long)addr));
  }
}

void Memory::mustRead(uint64_t addr, void *buf, size_t n) {
  if (n && !read(addr, buf, n)) {
    throw ProgramAddressFault(
        EXIT_INTERNAL,
        fmt("internal error: UcError('Invalid memory read') at 0x%llx",
            (unsigned long long)addr));
  }
}

void Memory::mustWrite(uint64_t addr, const void *buf, size_t n) {
  if (n && !write(addr, buf, n)) {
    throw ProgramAddressFault(
        EXIT_INTERNAL,
        fmt("internal error: UcError('Invalid memory write') at 0x%llx",
            (unsigned long long)addr));
  }
}

void Memory::mustStore(uint64_t addr, const void *buf, size_t n) {
  if (n && !store(addr, buf, n)) {
    throw ProgramAddressFault(
        EXIT_INTERNAL,
        fmt("a system call cannot write to 0x%llx", (unsigned long long)addr));
  }
}

Bytes Memory::readBytes(uint64_t addr, size_t n) {
  Bytes b(n);
  mustRead(addr, b.mutableData(), n);
  return b;
}

uint64_t Memory::readWord(uint64_t addr, int n) {
  uint64_t v = 0;
  mustRead(addr, &v, n);
  return v;
}

void Memory::writeWord(uint64_t addr, uint64_t v, int n) {
  mustWrite(addr, &v, n);
}

std::string Memory::cstring(uint64_t addr, size_t max) {
  std::string out;

  while (out.size() < max) {
    uint8_t c;
    mustRead(addr + out.size(), &c, 1);

    if (!c)
      break;

    out.push_back((char)c);
  }

  return out;
}

std::string Memory::path(uint64_t addr) { return hostPath(cstring(addr)); }

uint8_t *hostBlock(const Bytes &d, uint64_t off, uint64_t filesize,
                   uint64_t size) {
  if (!d.mapped() || filesize > size || off + filesize > d.size())
    return nullptr;

  uint64_t foff = d.fileOff() + off;
  const uint64_t page = (uint64_t)sysconf(_SC_PAGESIZE);

  if (foff % page)
    return nullptr;

  void *p = mmap(nullptr, size, PROT_READ | PROT_WRITE,
                 MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (p == MAP_FAILED)
    return nullptr;

  // a mapping of a part of a host page would show the file behind FILESIZE
  uint64_t fp = filesize & ~(page - 1);
  if (fp && mmap(p, fp, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_FIXED, d.fd(),
                 foff) == MAP_FAILED) {
    munmap(p, size);
    return nullptr;
  }

  memcpy((uint8_t *)p + fp, d.data() + off + fp,
         filesize - fp); // the last partial page: the zeros after it stay
  return (uint8_t *)p;
}

bool Memory::mapFile(uint64_t addr, uint64_t size, int prot, const Bytes &d,
                     uint64_t off, uint64_t filesize, bool guestWrites) {
  if (!map(addr, size, prot))
    return false;

  return !filesize || write(addr, d.data() + off, filesize);
}

bool Memory::discard(uint64_t addr, uint64_t size) {
  static const uint8_t Zeros[65536] = {};

  for (uint64_t done = 0; done < size;) {
    size_t n = (size_t)std::min<uint64_t>(sizeof Zeros, size - done);

    if (!write(addr + done, Zeros, n))
      return false;

    done += n;
  }

  return true;
}

void Memory::writeAuthPointers(const std::vector<AuthPointer> &pointers) {
  for (auto &p : pointers)
    writeWord(p.addr, p.value, 8);
}

size_t Memory::hostMappings() {
  static const size_t Count = [] {
    unsigned long n = 65530;

    if (FILE *f = fopen("/proc/sys/vm/max_map_count", "re")) {
      if (fscanf(f, "%lu", &n) != 1)
        n = 65530;

      fclose(f);
    }

    return (size_t)n;
  }();
  return Count;
}

void Memory::tooManyMappings() {
  static bool warned;

  if (!warned) {
    warned = true;
    fprintf(stderr,
            "macho-run: warning: the program needs more mappings than the host "
            "allows (vm.max_map_count = %zu): mmap "
            "and mprotect fail with ENOMEM\n",
            hostMappings());
  }
}

bool Memory::coverTail(uint64_t addr) {
  const uint64_t page = (uint64_t)sysconf(_SC_PAGESIZE);

  if (page >= programPage)
    return false;

  const uint64_t start = addr - addr % programPage, end = start + programPage;
  std::lock_guard<std::mutex> l(tailLock);
  uint64_t a = start;

  while (a < end && fileHasPage(a))
    a += page;

  if (a == start)
    return false;

  if (a < end) {
    if (!putZeros(a, end - a))
      return false;

    if (isShared(start)) {
      tails[a] = end;
      hasTails = true;
    }
  }

  return true; // also when another thread has covered it, or the file has grown
}

void Memory::checkTails() {
  if (!hasTails)
    return;

  std::lock_guard<std::mutex> l(tailLock);

  for (auto it = tails.begin(); it != tails.end();)
    if (showFile(it->first, it->second - it->first))
      it = tails.erase(it);
    else
      ++it;

  hasTails = !tails.empty();
}

void Memory::forgetTails(uint64_t addr, uint64_t end) {
  if (hasTails) {
    std::lock_guard<std::mutex> l(tailLock);
    tails.erase(tails.lower_bound(addr), tails.lower_bound(end));
    hasTails = !tails.empty();
  }
}

bool Memory::coverRange(uint64_t addr, uint64_t n) {
  const uint64_t page = (uint64_t)sysconf(_SC_PAGESIZE);

  for (uint64_t a = addr - addr % page; a < addr + n; a += page)
    if (!fileHasPage(a) && !coverTail(a))
      return false;

  return true;
}

bool Memory::copyFile(uint64_t addr, uint8_t *p, void *buf, size_t n,
                      bool write) {
  void *to = write ? p : buf;
  const void *from = write ? buf : p;
  return guardedCopy(to, from, n) ||
         (coverRange(addr, n) && guardedCopy(to, from, n));
}
