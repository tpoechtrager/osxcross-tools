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

#ifndef OSXCROSS_MACHO_RUN_CPU_DYNARMIC_ACCESS_H
#define OSXCROSS_MACHO_RUN_CPU_DYNARMIC_ACCESS_H

// What every memory access of translated code that goes to a callback needs:
// the lock of the regions, the lookup and the copy. Inline in all files that
// use it. dynarmic.h includes it at its end.

#include "support/bus-guard.h"
#include <cstring>
#include <sys/uio.h>
#include <thread>
#include <unistd.h>

namespace dynarmic {

inline DynarmicCpu::Reading::Reading(DynarmicCpu &cpu) {
  if (!cpu.real)
    return;

  mine = &cpu.self().reading;

  for (;;) {
    // sequentially consistent, as the accesses of Changing: one of the two sees
    // the other
    mine->store(1);

    if (!cpu.changing.load())
      return;

    mine->store(0);

    while (cpu.changing.load())
      std::this_thread::yield();
  }
}

inline DynarmicCpu::Reading::~Reading() {
  if (mine)
    mine->store(0, std::memory_order_release);
}

inline DynarmicCpu::Changing::Changing(DynarmicCpu &cpu) : cpu(cpu) {
  if (!cpu.threadsRun())
    return;

  cpu.changing.store(true);

  for (auto &kv : cpu.threads)
    while (kv.second->reading.load())
      std::this_thread::yield();
}

inline DynarmicCpu::Changing::~Changing() {
  cpu.changing.store(false, std::memory_order_release);
}

inline DynarmicCpu::Regions::const_iterator
DynarmicCpu::find(uint64_t addr) const {
  if (!real && lastFound != regions.end() && addr >= lastFound->first &&
      addr < lastFound->second.end) {
    return lastFound;
  }

  auto it = regions.upper_bound(addr);
  const auto found =
      it == regions.begin() || addr >= (--it)->second.end ? regions.end() : it;

  if (!real)
    lastFound = found;

  return found;
}

// Whether [addr, addr + n) is mapped and every page has one of the rights PROT
// (0: any page will do). BAD: the first byte for which that is not so.
inline bool DynarmicCpu::allowed(uint64_t addr, uint64_t n, int prot,
                                 uint64_t *bad) const {
  for (uint64_t a = addr, k = n; k;) {
    auto it = find(a);

    if (it == regions.end() || (prot && !(it->second.prot & prot))) {
      if (bad)
        *bad = a;

      return false;
    }

    const uint64_t part = std::min(k, it->second.end - a);
    a += part;
    k -= part;
  }

  return true;
}

// The CPU ignores the top byte of a data address.
inline uint64_t untagged(uint64_t addr) { return addr & ~ptrauth::Tag; }

// Copies *V from or to ADDR, where the program may do that. False when the host
// cannot: the page of a mapped file lies behind the end of the file.
template <class T> bool DynarmicCpu::access(uint64_t addr, T *v, bool write) {
  auto it = find(addr);

  if (it != regions.end() && it->second.file) {
    uint8_t *p = base + addr;
    return guarded([=] {
             if (write)
               memcpy(p, v, sizeof *v);
             else
               memcpy(v, p, sizeof *v);
           }) ||
           copyFile(addr, p, v, sizeof *v, write);
  }

  if (it != regions.end() &&
      (it->second.shared ||
       (!it->second.anonymous && !self().jit().InInterpreter()))) {
    const iovec here = {v, sizeof *v}, there = {base + addr, sizeof *v};
    return (write ? process_vm_writev(getpid(), &here, 1, &there, 1, 0)
                  : process_vm_readv(getpid(), &here, 1, &there, 1, 0)) ==
           (ssize_t)sizeof *v;
  }

  if (write)
    memcpy(base + addr, v, sizeof *v);
  else
    memcpy(v, base + addr, sizeof *v);

  return true;
}

template <class T> T DynarmicCpu::load(uint64_t tagged) {
  const uint64_t addr = untagged(tagged);
  Reading lock(*this);
  T v{};
  uint64_t bad;

  if (!allowed(addr, sizeof v, MEM_R | MEM_W, &bad))
    raise(bad | (tagged & ptrauth::Tag), READ);
  else if (!access(addr, &v, false))
    raise(lostByte(addr, sizeof v) | (tagged & ptrauth::Tag), READ);

  return v;
}

template <class T> void DynarmicCpu::store(uint64_t tagged, const T &v) {
  const uint64_t addr = untagged(tagged);
  Reading lock(*this);
  uint64_t bad;

  if (!allowed(addr, sizeof v, MEM_W, &bad))
    raise(bad | (tagged & ptrauth::Tag), WRITE);
  else if (!access(addr, const_cast<T *>(&v), true))
    raise(lostByte(addr, sizeof v) | (tagged & ptrauth::Tag), WRITE);
}
} // namespace dynarmic

#endif // OSXCROSS_MACHO_RUN_CPU_DYNARMIC_ACCESS_H
