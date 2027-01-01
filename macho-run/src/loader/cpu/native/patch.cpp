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

// The loader's part of replacing instructions that the CPU lacks
// (native-runner/patch-aarch64.h). MACHO_RUN_PATCH=0 switches it off: the
// helper then emulates each execution. MACHO_RUN_INSN_COUNTS=1 prints what was
// emulated and replaced when the program ends.
#ifdef __linux__
#include "../../../native-runner/insn-aarch64.h"
#include "native.h"
#include "support/own-descriptors.h"
#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <sys/mman.h>
#include <unistd.h>
#if defined(__linux__) && defined(__aarch64__)
#include <sys/auxv.h>
#endif

namespace native {
// A 64-bit integer in a struct is only 4-byte aligned on i386. InsnCounters has
// nothing but such integers and starts a mapping, so they are 8-byte aligned,
// which the compiler has to know for an atomic load.
typedef uint64_t __attribute__((aligned(8))) Counter;
static_assert(offsetof(InsnCounters, emulated) % 8 == 0 &&
                  offsetof(InsnCounters, patched) % 8 == 0,
              "the counters must be 8-byte aligned");

// The CPU lacks one of the features that the helper replaces instructions of.
// On others the program needs no areas for stubs. The bits are those of
// asm/hwcap.h, which older headers do not all define. LOR came with LSE.
static bool lacksReplaced() {
#if defined(__linux__) && defined(__aarch64__)
  const unsigned long lse = 1ul << 8, rcpc = 1ul << 15, dpb = 1ul << 16,
                      rcpc2 = 1ul << 26, pauth = 1ul << 30, dpb2 = 1;
  const unsigned long all = lse | rcpc | dpb | rcpc2 | pauth;
  return (getauxval(AT_HWCAP) & all) != all || !(getauxval(AT_HWCAP2) & dpb2);
#else
  return false;
#endif
}

void NativeCpu::startPatches() {
  const char *text = getenv("MACHO_RUN_PATCH");
  patches =
      slots == a64Slots() && lacksReplaced() && !(text && !strcmp(text, "0"));
}

// Room for one stub (80 bytes) in 640 bytes of text. Clang has an instruction
// for a stub in 1200 bytes.
uint64_t NativeCpu::stubSize(uint64_t textSize) const {
  const uint64_t unit = 64 << 10, most = 16 << 20;
  return patches ? std::min(std::max(roundup(textSize / 8, unit), unit), most)
                 : 0;
}

void NativeCpu::patchText(uint64_t addr, uint64_t size, uint64_t stubs,
                          uint64_t stubSize) {
  if (!patches)
    return;

  // Pages that are not the file's any more are shared with the helper: a change
  // there would show in this process and in the children of the program.
  for (auto it = fileback.lower_bound(addr);
       it != fileback.end() && it->second <= addr + size; ++it) {
    const Region *r = find(it->first);

    if (!r || r->end < it->second || r->prot != (MEM_R | MEM_X))
      continue;

    ops.push_back({PATCH_TEXT, it->first, it->second - it->first,
                   stubs | stubSize >> 16, -1, false, nullptr, false});
    stubAreas[stubs] = stubs + stubSize;
  }
}

void NativeCpu::forgetStubs(uint64_t a, uint64_t e) {
  for (auto it = stubAreas.begin(); it != stubAreas.end();)
    it = it->first < e && it->second > a ? stubAreas.erase(it) : std::next(it);
}

void NativeCpu::startCounters() {
  const char *text = getenv("MACHO_RUN_INSN_COUNTS");

  if (slots != a64Slots() || !text || strcmp(text, "1"))
    return;

  LoaderFdLimit raised;
  const int fd = loaderFd(memfd_create("macho-run-counts", MFD_CLOEXEC));
  void *p = fd >= 0 && ftruncate(fd, sizeof *counters) == 0
                ? mmap(nullptr, sizeof *counters, PROT_READ | PROT_WRITE,
                       MAP_SHARED, fd, 0)
                : MAP_FAILED;

  if (p == MAP_FAILED)
    throw Fail(EXIT_INTERNAL, "cannot create the memory for the counters");

  counters = static_cast<InsnCounters *>(p);
  ops.push_back({INSN_COUNTS, 0, 0, 0, fd, true, nullptr, false});
}

// One line for each process of the program, so that a script can add them up.
void NativeCpu::printCounters() {
  if (!counters)
    return;

  std::string line =
      fmt("macho-run: %s: instructions of process %d:", programArgv[0].c_str(),
          (int)getpid());
  auto add = [&](const char *what, const Counter *counts) {
    std::map<std::string, uint64_t> sums; // several kinds belong to a feature

    for (int i = 0; i < 64; i++)
      if (const uint64_t n = __atomic_load_n(&counts[i], __ATOMIC_RELAXED))
        sums[a64_feature((a64_kind)i)] += n;

    for (auto &s : sums) {
      line += fmt(" %s.%s=%llu", what, s.first.c_str(),
                  (unsigned long long)s.second);
    }
  };

  add("emulated", counters->emulated);
  add("replaced", counters->patched);
  line += fmt(
      " retried=%llu rewound=%llu finished=%llu faulted=%llu no-stub=%llu\n",
      (unsigned long long)counters->retried,
      (unsigned long long)counters->rewound,
      (unsigned long long)counters->finished,
      (unsigned long long)counters->faulted,
      (unsigned long long)counters->noStub);
  fputs(line.c_str(), stderr);
  counters = nullptr; // once
}
} // namespace native
#endif
