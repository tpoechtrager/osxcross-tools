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

// Exclusive and atomic accesses of a program under dynarmic.
#include "dynarmic.h"
#include "support/bus-guard.h"
#include <cstring>
#include <emmintrin.h>

namespace dynarmic {
// T is an integer: also the 16 bytes of a casp go through cmpxchg16b in one
// piece (-mcx16).
template <class T>
bool DynarmicCpu::exchange(uint64_t tagged, T &expected, T desired) {
  const uint64_t addr = untagged(tagged);
  Reading lock(*this);
  uint64_t bad;

  if (!allowed(addr, sizeof(T), MEM_W, &bad)) {
    raise(bad | (tagged & ptrauth::Tag), WRITE);
    return false;
  }

  // Also what Apple's CPUs can do with an address that is not a multiple of the
  // size. cmpxchg16b needs that.
  if (sizeof(T) == 16 ? addr % 16 : addr % 16 + sizeof(T) > 16) {
    misaligned(addr);
    return false;
  }

  const T want = expected;
  auto swap = [&] {
    expected = __sync_val_compare_and_swap((T *)(base + addr), want, desired);
  };

  if (!find(addr)->second.file) {
    swap();
  } else if (!guarded(swap) &&
             !(coverRange(addr, sizeof(T)) && guarded(swap))) {
    raise(tagged, WRITE);
    return false;
  }

  return expected == want;
}

void DynarmicCpu::misaligned(uint64_t addr) {
  raise(addr, WRITE);
  Fault &f = *self().fault;
  f.code = EXIT_ALIGN_FAULT;
  f.text = "data abort (alignment fault of an exclusive or ordered access)";
  f.sig = 10;
  f.sigCode = 1;
}

template <class T, class V>
bool DynarmicCpu::storeExclusive(uint64_t addr, V value, V expected) {
  // Apple's CPUs only need an access inside 16 bytes
  if (addr % 16 + sizeof(V) > 16) {
    misaligned(addr);
    return false;
  }

  T e, d;
  memcpy(&e, &expected, sizeof e);
  memcpy(&d, &value, sizeof d);
  return exchange(addr, e, d);
}

// Whether INSN, a ldp or stp of two 64-bit registers, is an atomic access of 16
// bytes: Clang writes a load as ldp and dmb ishld, and a store as dmb ish and
// stp. dynarmic makes two accesses of every pair.
bool DynarmicCpu::isAtomicPair(uint64_t pc, uint32_t insn) {
  const uint32_t dmbIshld = 0xd50339bf, dmbIsh = 0xd5033bbf;

  switch (insn & 0xffc00000) {
  case 0xa9400000: // ldp with an offset
    return readCode(pc + 4) == dmbIshld;
  case 0xa9000000: // stp with an offset
    return readCode(pc - 4) == dmbIsh;
  }

  return false;
}

// Runs the atomic pair at PC. False if there is none.
bool DynarmicCpu::atomicPair(uint64_t pc) {
  std::optional<uint32_t> insn;
  {
    Reading lock(*this);
    insn = readCode(pc);

    if (!insn || !isAtomicPair(pc, *insn))
      return false;
  }

  const uint32_t second = *insn >> 10 & 31, n = *insn >> 5 & 31,
                 first = *insn & 31;
  const uint64_t tagged =
                     regOrSp(n) +
                     (uint64_t)((int64_t)((int32_t)(*insn << 10) >> 25) * 8),
                 addr = untagged(tagged);
  const bool write = !(*insn >> 22 & 1);
  uint64_t v[2] = {regOrZero(first), regOrZero(second)};

  if (addr % 16) { // two accesses on every CPU
    for (int i = 0; i < 2 && !self().fault; i++)
      if (write)
        store(tagged + 8 * i, v[i]);
      else
        v[i] = load<uint64_t>(tagged + 8 * i);
  } else {
    Reading lock(*this);

    if (!allowed(addr, 16, write ? MEM_W : MEM_R | MEM_W)) {
      raise(tagged, write ? WRITE : READ);
    } else {
      // CPUs with AVX, which the loads of vectors rely on as well, make one
      // access of an aligned vector.
      auto go = [&] {
        if (write) {
          _mm_store_si128((__m128i *)(base + addr),
                          _mm_loadu_si128((const __m128i *)v));
        } else {
          _mm_storeu_si128((__m128i *)v,
                           _mm_load_si128((const __m128i *)(base + addr)));
        }
      };

      if (!guarded(go) && !(coverRange(addr, 16) && guarded(go)))
        raise(tagged, write ? WRITE : READ);
    }
  }

  if (self().fault)
    return true;

  if (!write) {
    setRegOrZero(first, v[0]);
    setRegOrZero(second, v[1]);
  }

  self().jit().SetPC(pc + 4);
  return true;
}

bool DynarmicCpu::MemoryWriteExclusive8(uint64_t a, uint8_t v,
                                        uint8_t expected) {
  return storeExclusive<uint8_t>(a, v, expected);
}

bool DynarmicCpu::MemoryWriteExclusive16(uint64_t a, uint16_t v,
                                         uint16_t expected) {
  return storeExclusive<uint16_t>(a, v, expected);
}

bool DynarmicCpu::MemoryWriteExclusive32(uint64_t a, uint32_t v,
                                         uint32_t expected) {
  return storeExclusive<uint32_t>(a, v, expected);
}

bool DynarmicCpu::MemoryWriteExclusive64(uint64_t a, uint64_t v,
                                         uint64_t expected) {
  return storeExclusive<uint64_t>(a, v, expected);
}

bool DynarmicCpu::MemoryWriteExclusive128(uint64_t a, A64::Vector v,
                                          A64::Vector expected) {
  return storeExclusive<unsigned __int128>(a, v, expected);
}

A64::AtomicCompareExchangeResult
DynarmicCpu::MemoryAtomicCompareExchange(uint64_t addr, size_t size,
                                         void *expected, const void *desired) {
  bool ok = false;

  switch (size) {
  case 1:
    ok = exchange(addr, *(uint8_t *)expected, *(const uint8_t *)desired);
    break;
  case 2:
    ok = exchange(addr, *(uint16_t *)expected, *(const uint16_t *)desired);
    break;
  case 4:
    ok = exchange(addr, *(uint32_t *)expected, *(const uint32_t *)desired);
    break;
  case 8:
    ok = exchange(addr, *(uint64_t *)expected, *(const uint64_t *)desired);
    break;
  default: {
    unsigned __int128 e, d;
    memcpy(&e, expected, sizeof e);
    memcpy(&d, desired, sizeof d);
    ok = exchange(addr, e, d);
    memcpy(expected, &e, sizeof e);
  }
  }

  return self().fault ? A64::AtomicCompareExchangeResult::Abort
         : ok         ? A64::AtomicCompareExchangeResult::Exchanged
                      : A64::AtomicCompareExchangeResult::Mismatch;
}
} // namespace dynarmic
