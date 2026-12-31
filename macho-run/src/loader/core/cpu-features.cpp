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

#include "core/cpu-features.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#ifdef __linux__
#include <sys/auxv.h>
#include <sys/personality.h>
#if defined(__x86_64__) || defined(__i386__)
#include <cpuid.h>
#endif
#endif

#ifdef __linux__
namespace {

// MACHO_RUN_TEST_CPU_WITHOUT=lse,avx2,aarch32,pauth: for the tests only,
// features that the loader treats as missing.
bool removedForTest(const char *name) {
  const char *list = getenv("MACHO_RUN_TEST_CPU_WITHOUT");

  while (list && *list) {
    const size_t n = strcspn(list, ",");
    bool same = n == strlen(name);

    for (size_t i = 0; same && i < n; i++)
      same = tolower((unsigned char)list[i]) == tolower((unsigned char)name[i]);

    if (same)
      return true;

    list += n + (list[n] == ',');
  }

  return false;
}

} // namespace
#endif

bool nativeHostRuns(ArchKind arch) {
#if !defined(__linux__)
  (void)arch;
  return false;
#elif defined(__x86_64__)
  return arch == ARCH_X86_64 || arch == ARCH_I386;
#elif defined(__i386__)
  return arch == ARCH_I386;
#elif defined(__aarch64__)
  return arch == ARCH_ARM64 || arch == ARCH_ARM64_32 || arch == ARCH_ARM32;
#elif defined(__arm__)
  return arch == ARCH_ARM32;
#else
  (void)arch;
  return false;
#endif
}

bool hostHasAarch32() {
#if defined(__linux__) && defined(__aarch64__)
  // arm64 Linux refuses the 32-bit personality on a CPU without AArch32 at EL0.
  const int old = personality(0xffffffff);
  const bool has = old >= 0 && personality(PER_LINUX32) >= 0;

  if (old >= 0)
    personality((unsigned long)old);

  return has && !removedForTest("aarch32");
#elif defined(__linux__) && defined(__arm__)
  return !removedForTest("aarch32"); // a 32-bit build runs on such a CPU
#else
  return false;
#endif
}

bool hostHasPauth() {
#if defined(__linux__) && defined(__aarch64__)
  // HWCAP_PACA
  return (getauxval(AT_HWCAP) & (1ul << 30)) && !removedForTest("pauth");
#else
  return false;
#endif
}

std::vector<std::string> missingArm64Features() {
  std::vector<std::string> missing;
#if defined(__linux__) && defined(__aarch64__)
  const unsigned long caps = getauxval(AT_HWCAP), caps2 = getauxval(AT_HWCAP2);
  // The bits of asm/hwcap.h, which older headers do not all define. The helper
  // also emulates FlagM2, SB, DIT, SSBS, DPB, DPB2, SPECRES, LOR and pointer
  // authentication, which programs hardly notice: they are not listed.
  const struct {
    const char *name;
    unsigned long bits, bits2;
  } features[] = {
      {"LSE", 1ul << 8, 0},
      {"RCpc", 1ul << 15, 0},
      {"RCpc2", 1ul << 26, 0},
      {"DotProd", 1ul << 20, 0},
      {"AES", 1ul << 3, 0},
      {"PMULL", 1ul << 4, 0},
      {"SHA1", 1ul << 5, 0},
      {"SHA256", 1ul << 6, 0},
      {"SHA3", 1ul << 17, 0},
      {"SHA512", 1ul << 21, 0},
      {"CRC32", 1ul << 7, 0},
      {"RDM", 1ul << 12, 0},
      {"FP16", 1ul << 9 | 1ul << 10, 0},
      {"FHM", 1ul << 23, 0},
      {"FCMA", 1ul << 14, 0},
      {"JSCVT", 1ul << 13, 0},
      {"FRINTTS", 0, 1ul << 8},
      {"FlagM", 1ul << 27, 0},
  };

  for (const auto &f : features) {
    if ((caps & f.bits) != f.bits || (caps2 & f.bits2) != f.bits2 ||
        removedForTest(f.name)) {
      missing.push_back(f.name);
    }
  }
#endif
  return missing;
}

std::vector<std::string> missingHaswellFeatures() {
  std::vector<std::string> missing;
#if defined(__linux__) && (defined(__x86_64__) || defined(__i386__))
  unsigned a, b, c1 = 0, d, b7 = 0, c81 = 0;

  if (!__get_cpuid(1, &a, &b, &c1, &d))
    c1 = 0;

  if (__get_cpuid_max(0, nullptr) >= 7) {
    unsigned c;
    __cpuid_count(7, 0, a, b7, c, d);
  }

  if (!__get_cpuid(0x80000001, &a, &b, &c81, &d))
    c81 = 0;

  // AVX also needs the kernel to save the YMM registers (OSXSAVE, XCR0 bits 1
  // and 2).
  bool ymm = false;

  if (c1 & (1u << 27)) {
    uint32_t lo, hi;
    // xgetbv
    __asm__ volatile(".byte 0x0f, 0x01, 0xd0" : "=a"(lo), "=d"(hi) : "c"(0));
    ymm = (lo & 6) == 6;
  }

  const struct {
    const char *name;
    bool present;
  } features[] = {
      {"AVX", ymm && (c1 & (1u << 28))}, {"AVX2", ymm && (b7 & (1u << 5))},
      {"FMA", ymm && (c1 & (1u << 12))}, {"F16C", ymm && (c1 & (1u << 29))},
      {"BMI1", (b7 & (1u << 3)) != 0},   {"BMI2", (b7 & (1u << 8)) != 0},
      {"LZCNT", (c81 & (1u << 5)) != 0}, {"MOVBE", (c1 & (1u << 22)) != 0}};

  for (const auto &f : features)
    if (!f.present || removedForTest(f.name))
      missing.push_back(f.name);
#endif
  return missing;
}

bool nativeHostRunsHaswell() {
  return nativeHostRuns(ARCH_X86_64) && missingHaswellFeatures().empty();
}

std::string listFeatures(const std::vector<std::string> &names) {
  std::string s;

  for (size_t i = 0; i < names.size(); i++)
    s += (i == 0 ? "" : i + 1 == names.size() ? " and " : ", ") + names[i];

  return s;
}

std::string x86Feature(const uint8_t *insn,
                       const std::vector<std::string> &missing) {
  int i = 0;
  bool repeat = false;

  // Legacy prefixes and REX.
  while (i < 4 && (insn[i] == 0x66 || insn[i] == 0xf2 || insn[i] == 0xf3 ||
                   (insn[i] & 0xf0) == 0x40)) {
    repeat = repeat || insn[i] == 0xf2 || insn[i] == 0xf3;
    i++;
  }

  if (insn[i] == 0x62)
    return "AVX-512";

  // VEX: AVX, AVX2, FMA, F16C, BMI1 and BMI2. Name all of those that the host
  // lacks.
  if (insn[i] == 0xc4 || insn[i] == 0xc5) {
    std::vector<std::string> vex;

    for (const std::string &m : missing)
      if (m != "LZCNT" && m != "MOVBE")
        vex.push_back(m);

    return listFeatures(vex);
  }

  if (!repeat && insn[i] == 0x0f && insn[i + 1] == 0x38 &&
      (insn[i + 2] & 0xfe) == 0xf0 &&
      std::find(missing.begin(), missing.end(), "MOVBE") != missing.end()) {
    return "MOVBE";
  }

  return "";
}
