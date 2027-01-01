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

// The start of the dynarmic backend: its configuration of dynarmic, its Jits
// and the cache of translations.
#include "dynarmic.h"
#include "support/bus-guard.h"
#include <cstring>

namespace dynarmic {
__thread DynarmicCpu::Thread *DynarmicCpu::currentThread = nullptr;

__thread std::unique_lock<std::mutex> *DynarmicCpu::currentLock = nullptr;

DynarmicCpu::DynarmicCpu(CpuHandler *h, bool ilp32, bool realThreads,
                         const std::string &cacheDir, uint64_t cacheSize)
    : handler(h), ilp32(ilp32), real(realThreads) {
  void *p = reserveArena();

  if (p == MAP_FAILED) {
    throw Fail(EXIT_INTERNAL,
               fmt("--dynarmic: cannot reserve 64 TB of address space: %s",
                   strerror(errno)));
  }

  base = (uint8_t *)p;

  if (real)
    cache = TranslationCache::open(cacheDir, cacheSize << 20);
}

// MACHO_RUN_TEST_CODE_SIZE=<MB>: for the tests only, less space for
// translations, so that it fills up.
static size_t codeSize() {
  const char *s = getenv("MACHO_RUN_TEST_CODE_SIZE");
  return s ? std::max(strtoul(s, nullptr, 10), 32ul) << 20 : CodeSize;
}

A64::UserConfig DynarmicCpu::config() {
  A64::UserConfig c{this};
  c.global_monitor = &monitor;
  c.fastmem_pointer = (uintptr_t)base;
  c.fastmem_address_space_bits = ArenaBits;
  c.silently_mirror_fastmem = false;
  // Inline atomics do not check the address: one between 2^46 and 2^47 can hit
  // the memory of the loader. But without them, casp gets a wrong address when
  // dynarmic runs out of host registers.
  c.fastmem_atomics = true;
  c.recompile_on_atomic_fastmem_failure = true;
  // The registers are those before the instruction when an access faults.
  c.check_halt_on_memory_access = true;
  c.check_halt_on_indirect_branch = true;
  c.halt_check_all_links = true;
  c.flags_look_ahead = false;
  c.define_unpredictable_behaviour = true;
  // Without checked pointers, the instructions of pointer authentication do
  // nothing. Otherwise dynarmic leaves them to InterpreterFallback. It has
  // pacga itself.
  c.ptrauth_address_keys_disabled = !pointersChecked;
  c.ptrauth_address_layout =
      A64::PAuthAddressLayout{ptrauth::AddressBits, false, true};
  c.ptrauth_generic_key = {{0x636920d871574e69ull, 0x0801f2e2858efc16ull}};
  // The timebase of Apple's CPUs.
  c.cntfrq_el0 = 24000000;
  c.wall_clock_cntpct = true;

  if (real) {
    c.shared_translations = true;
    // Counting instructions crashes with shared translations. HaltExecution
    // interrupts a thread.
    c.enable_cycle_counting = false;
    // An exclusive store is a compare-and-swap with the value that the load has
    // read. The global monitor would also notice a value that changed and
    // changed back, but it is one lock for all threads, and every store would
    // look at the state of every thread.
    c.fastmem_exclusive_access = true;
    c.unsafe_optimizations = true;
    c.optimizations = Dynarmic::all_safe_optimizations |
                      Dynarmic::OptimizationFlag::Unsafe_IgnoreGlobalMonitor;
    c.code_cache_size = codeSize();
    c.code_cache_low_water = CodeReserve;
    c.code_cache_low_halt = CodeFull;
    // Code that runs only a few times is interpreted: most blocks at the start
    // of a program. 16 was the fastest of 0 to 64, with and without the cache
    // on disk.
    c.interpret_threshold = 16;
  } else {
    c.enable_cycle_counting = true;
    // A store-exclusive across 16 bytes has to fault, which only the callback
    // notices.
    c.fastmem_exclusive_access = false;
  }

  return c;
}

void DynarmicCpu::makeJit(Thread &t) {
  A64::UserConfig c = config();
  c.tpidr_el0 = &t.tpidr;
  c.tpidrro_el0 = &t.tpidrro;

  if (!real) {
    t.theJit.emplace(c);
  } else {
    if (!code)
      code = A64::Jit::MakeSharedCode(c);

    t.theJit.emplace(c, code);
  }

  watchBusErrors(); // after dynarmic, which handles a SIGBUS of translated code
}

bool DynarmicCpu::enablePtrauth() {
  if (mainThread.theJit)
    return false;

  pointersChecked = true;
  return true;
}

void DynarmicCpu::writeAuthPointers(const std::vector<AuthPointer> &pointers) {
  for (const AuthPointer &p : pointers) {
    const uint64_t modifier =
        p.addressDiversity
            ? (p.addr & 0xffffffffffffull) | (uint64_t)p.diversity << 48
            : p.diversity;
    writeWord(p.addr,
              pointersChecked
                  ? ptrauth::sign(p.value, modifier, (ptrauth::Key)p.key)
                  : p.value,
              8);
  }
}

// Before the program runs.
void DynarmicCpu::startCache() {
  if (cache) {
    A64::Jit &jit = mainThread.jit(); // makes the space for translations
    // Machine::prepareProgram gives main of a dynamically linked program to the
    // start code of the C library.
    const uint64_t main = jit.GetRegister(1);
    cache->start(code, codeSize() | (uint64_t)pointersChecked, codeSize(),
                 stripPointer(main ? main : jit.GetPC()));
  }
}

// The program ends or starts another one.
void DynarmicCpu::saveCode() {
  if (cache)
    cache->save();
}

} // namespace dynarmic

std::string dynarmicCommit() { return DYNARMIC_COMMIT; }

bool dynarmicCanReserve() {
  void *p = dynarmic::reserveArena();

  if (p == MAP_FAILED)
    return false;

  munmap(p, dynarmic::ArenaSize);
  return true;
}

std::unique_ptr<Cpu> makeDynarmicCpu(CpuHandler *h, bool ilp32,
                                     bool realThreads,
                                     const std::string &cacheDir,
                                     uint64_t cacheSize) {
  return std::unique_ptr<Cpu>(
      new dynarmic::DynarmicCpu(h, ilp32, realThreads, cacheDir, cacheSize));
}
