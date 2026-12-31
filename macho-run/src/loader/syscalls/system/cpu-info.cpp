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

// The CPUs that the program sees: their number, caches, performance levels,
// name and features, and their times.
#include "../../../macho-runtime/include/mrun-sysinfo.h"
#include "core/machine.h"
#include "syscalls/system/cpu-info.h"
#include "syscalls/system/proc-files.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <unistd.h>
#ifdef __linux__
#include <sched.h>
#include <sys/auxv.h>
#endif
#ifdef __APPLE__
#include <sys/sysctl.h>
#endif

namespace {

#ifdef __linux__
// The CPUs that the program may use: those of the loader's affinity when it has
// real threads, else CPU 0 or the first one of the affinity.
std::vector<int> usableCpus(Machine &machine) {
  std::vector<int> cpus;
  cpu_set_t set;

  if (sched_getaffinity(0, sizeof set, &set) == 0) {
    for (int i = 0; i < CPU_SETSIZE; i++)
      if (CPU_ISSET(i, &set))
        cpus.push_back(i);
  }

  if (cpus.empty())
    cpus.push_back(0);

  if (!machine.cpu().realThreads())
    cpus.resize(1);

  return cpus;
}

uint64_t cpuCapacity(int cpu) {
  return constantNumber("/sys/devices/system/cpu/cpu" + std::to_string(cpu) +
                        "/cpu_capacity");
}

// Cores among CPUS: the CPUs with the same package and core ID are the threads
// of one core.
uint64_t countCores(const std::vector<int> &cpus) {
  std::vector<std::pair<long, long>> seen;

  for (int c : cpus) {
    std::string base =
        "/sys/devices/system/cpu/cpu" + std::to_string(c) + "/topology/";
    const std::string &core = constantFile(base + "core_id");
    const std::string &pkg = constantFile(base + "physical_package_id");

    if (core.empty())
      return cpus.size();

    std::pair<long, long> id(strtol(pkg.c_str(), nullptr, 10),
                             strtol(core.c_str(), nullptr, 10));

    if (std::find(seen.begin(), seen.end(), id) == seen.end())
      seen.push_back(id);
  }

  return seen.size();
}

// Cache size in bytes of CPU's cache of LEVEL (type "Data", "Instruction" or
// "Unified"), 0 when unknown.
uint64_t cacheSize(int cpu, int level, const char *type) {
  for (int i = 0; i < 8; i++) {
    std::string base = "/sys/devices/system/cpu/cpu" + std::to_string(cpu) +
                       "/cache/index" + std::to_string(i) + "/";
    const std::string &l = constantFile(base + "level");

    if (l.empty())
      break;

    const std::string &t = constantFile(base + "type");

    if (atoi(l.c_str()) == level && t.compare(0, strlen(type), type) == 0) {
      const std::string &s = constantFile(base + "size");
      uint64_t v = strtoull(s.c_str(), nullptr, 10);

      if (s.find('K') != std::string::npos)
        v <<= 10;
      else if (s.find('M') != std::string::npos)
        v <<= 20;

      return v;
    }
  }

  return 0;
}

// The performance levels of the CPUs: by CPU capacity (Arm), else by the core
// and atom CPU sets of hybrid x86.
void fillPerfLevels(mrun_sysinfo_host &h, const std::vector<int> &cpus) {
  std::vector<std::vector<int>> groups;
  std::vector<uint64_t> caps;

  std::vector<int> core = parseList(constantFile("/sys/devices/cpu_core/cpus"));
  std::vector<int> atom = parseList(constantFile("/sys/devices/cpu_atom/cpus"));

  if (!core.empty() && !atom.empty()) {
    groups.resize(2);

    for (int c : cpus) {
      bool isAtom = std::find(atom.begin(), atom.end(), c) != atom.end();
      groups[isAtom ? 1 : 0].push_back(c);
    }
  } else {
    for (int c : cpus) {
      uint64_t cap = cpuCapacity(c);
      size_t i = 0;

      while (i < caps.size() && caps[i] != cap)
        i++;

      if (i == caps.size()) {
        caps.push_back(cap);
        groups.emplace_back();
      }

      groups[i].push_back(c);
    }

    // The most capable first.
    std::vector<size_t> order(groups.size());

    for (size_t i = 0; i < order.size(); i++)
      order[i] = i;

    std::sort(order.begin(), order.end(),
              [&](size_t a, size_t b) { return caps[a] > caps[b]; });
    std::vector<std::vector<int>> sorted;

    for (size_t i : order)
      sorted.push_back(groups[i]);

    groups.swap(sorted);
  }

  groups.erase(
      std::remove_if(groups.begin(), groups.end(),
                     [](const std::vector<int> &g) { return g.empty(); }),
      groups.end());

  if (groups.size() > MRUN_MAX_PERFLEVELS) {
    for (size_t i = MRUN_MAX_PERFLEVELS; i < groups.size(); i++) {
      groups[MRUN_MAX_PERFLEVELS - 1].insert(
          groups[MRUN_MAX_PERFLEVELS - 1].end(), groups[i].begin(),
          groups[i].end());
    }

    groups.resize(MRUN_MAX_PERFLEVELS);
  }

  h.nperflevels = groups.size();

  for (size_t i = 0; i < groups.size(); i++) {
    h.perf[i].logical = groups[i].size();
    h.perf[i].physical = countCores(groups[i]);
    const char *name =
        i == 0 ? (groups.size() == 1 ? "Performance" : "Performance")
               : (i + 1 == groups.size() ? "Efficiency" : nullptr);

    if (name)
      snprintf(h.perf[i].name, sizeof h.perf[i].name, "%s", name);
    else
      snprintf(h.perf[i].name, sizeof h.perf[i].name, "Level %zu", i);
  }
}

// The value of KEY in the block of /proc/cpuinfo for CPU (the whole file for
// -1).
std::string cpuinfoValue(const std::string &text, int cpu, const char *key) {
  size_t from = 0, to = text.size();

  if (cpu >= 0) {
    size_t p = text.find("processor\t: " + std::to_string(cpu) + "\n");

    if (p == std::string::npos)
      return "";

    from = p;
    to = text.find("processor\t:", p + 1);

    if (to == std::string::npos)
      to = text.size();
  }

  size_t p = from;

  while ((p = text.find(key, p)) != std::string::npos && p < to) {
    bool lineStart = p == 0 || text[p - 1] == '\n';
    size_t c = text.find(':', p);
    size_t e = text.find('\n', p);

    if (lineStart && c != std::string::npos && e != std::string::npos &&
        c < e) {
      size_t b = text.find_first_not_of(" \t", c + 1);
      return b == std::string::npos || b > e ? "" : text.substr(b, e - b);
    }

    p++;
  }

  return "";
}

// The brand of the CPU as /proc/cpuinfo has it. Arm kernels give only the
// implementer and part of the CPU, named here for the Arm cores that are common
// in phones and boards. BEST is the fastest CPU of the program.
std::string cpuBrand(int best) {
  const std::string &t = constantFile("/proc/cpuinfo");
  static const char *const Keys[] = {"model name", "Hardware", "Model",
                                     "cpu model"};

  for (const char *k : Keys) {
    std::string v = cpuinfoValue(t, -1, k);

    if (!v.empty())
      return v;
  }

  std::string impl = cpuinfoValue(t, best, "CPU implementer");
  std::string part = cpuinfoValue(t, best, "CPU part");

  if (impl.empty() || part.empty())
    return "";

  static const struct {
    unsigned part;
    const char *name;
  } Arm[] = {
      {0xd03, "Cortex-A53"},  {0xd04, "Cortex-A35"},  {0xd05, "Cortex-A55"},
      {0xd07, "Cortex-A57"},  {0xd08, "Cortex-A72"},  {0xd09, "Cortex-A73"},
      {0xd0a, "Cortex-A75"},  {0xd0b, "Cortex-A76"},  {0xd0c, "Neoverse N1"},
      {0xd0d, "Cortex-A77"},  {0xd41, "Cortex-A78"},  {0xd44, "Cortex-X1"},
      {0xd46, "Cortex-A510"}, {0xd47, "Cortex-A710"}, {0xd48, "Cortex-X2"},
      {0xd4d, "Cortex-A715"}, {0xd4e, "Cortex-X3"},   {0xd80, "Cortex-A520"},
      {0xd81, "Cortex-A720"}, {0xd82, "Cortex-X4"}};
  unsigned pn = (unsigned)strtoul(part.c_str(), nullptr, 0);

  if (strtoul(impl.c_str(), nullptr, 0) == 0x41) {
    for (const auto &a : Arm)
      if (a.part == pn)
        return std::string("Arm ") + a.name;
  }

  return "CPU implementer " + impl + " part " + part;
}

uint64_t maxCpuFreqHz(const std::vector<int> &cpus) {
  uint64_t best = 0;

  for (int c : cpus) {
    best = std::max(best, 1000 * constantNumber("/sys/devices/system/cpu/cpu" +
                                                std::to_string(c) +
                                                "/cpufreq/cpuinfo_max_freq"));
  }

  if (!best) {
    const std::string &t = constantFile("/proc/cpuinfo");
    size_t p = t.find("cpu MHz");

    if (p != std::string::npos && (p = t.find(':', p)) != std::string::npos)
      best = (uint64_t)(strtod(t.c_str() + p + 1, nullptr) * 1e6);
  }

  return best;
}

#endif // __linux__

// The bits of Linux's HWCAP and HWCAP2 for AArch64 that the CPU model of
// Unicorn ("max") is taken to have: an Armv8.2 CPU with the cryptography,
// atomic, half precision and dot product extensions. The bit numbers are those
// of <asm/hwcap.h>, spelled out so that other hosts have them too.
const uint64_t UnicornHwcap = 1ull << 0 | 1ull << 1 | 1ull << 3 | 1ull << 4 |
                              1ull << 5 | 1ull << 6 | 1ull << 7 | 1ull << 8 |
                              1ull << 9 | 1ull << 10 | 1ull << 12 | 1ull << 17 |
                              1ull << 20 | 1ull << 21 | 1ull << 23;
// dynarmic lacks most vector instructions of FPHP and ASIMDHP (bits 9 and 10),
// ASIMDRDM (12) and ASIMDFHM (23).
const uint64_t DynarmicHwcap =
    UnicornHwcap & ~(1ull << 9 | 1ull << 10 | 1ull << 12 | 1ull << 23);

} // namespace

void describeCpus(Machine &machine, mrun_sysinfo_host &h) {
#ifdef __linux__
  std::vector<int> cpus = usableCpus(machine);
  h.ncpu = cpus.size();
  h.host_ncpu = std::max<long>(1, sysconf(_SC_NPROCESSORS_ONLN));
  h.physical = countCores(cpus);

  h.cpu_freq = maxCpuFreqHz(cpus);
  int c0 = cpus[0];
  h.l1i = cacheSize(c0, 1, "Instruction");
  h.l1d = cacheSize(c0, 1, "Data");
  h.l2 = cacheSize(c0, 2, "Unified");
  h.l3 = cacheSize(c0, 3, "Unified");
  h.cacheline =
      constantNumber("/sys/devices/system/cpu/cpu" + std::to_string(c0) +
                     "/cache/index0/coherency_line_size");
  fillPerfLevels(h, cpus);
  int best = cpus[0];

  for (int c : cpus)
    if (cpuCapacity(c) > cpuCapacity(best))
      best = c;

  snprintf(h.cpu_brand, sizeof h.cpu_brand, "%s", cpuBrand(best).c_str());

  if (machine.options().native) {
    h.hwcap = getauxval(AT_HWCAP);
    h.hwcap2 = getauxval(AT_HWCAP2);
  }
#else
  h.ncpu = h.host_ncpu = h.physical =
      std::max<long>(1, sysconf(_SC_NPROCESSORS_ONLN));
#ifdef __APPLE__
  size_t len = sizeof h.cpu_brand;
  sysctlbyname("machdep.cpu.brand_string", h.cpu_brand, &len, nullptr, 0);
#endif
#endif
  if (!machine.options().native) {
    h.hwcap = machine.options().dynarmic ? DynarmicHwcap : UnicornHwcap;
    h.hwcap2 = 0;
    snprintf(h.cpu_brand, sizeof h.cpu_brand, "%s %s",
             machine.options().dynarmic ? "dynarmic" : "Unicorn",
             machine.options().cpu.c_str());
  }
}

void defaultCpus(mrun_sysinfo_host &h) {
  if (!h.perf[0].logical) {
    h.nperflevels = 1;
    h.perf[0].logical = h.ncpu;
    h.perf[0].physical = h.physical;
    snprintf(h.perf[0].name, sizeof h.perf[0].name, "Performance");
  }

  if (!h.cacheline)
    h.cacheline = 64;
}

int64_t cpuTicks(Machine &machine, uint64_t buf, uint64_t size) {
  std::vector<mrun_cpu_ticks> rows;
#ifdef __linux__
  std::vector<int> cpus = usableCpus(machine);
  std::string st = readFile("/proc/stat");

  for (int c : cpus) {
    std::string key = "\ncpu" + std::to_string(c) + " ";
    size_t p = st.find(key);
    mrun_cpu_ticks t = {0, 0, 0, 0};

    if (p != std::string::npos) {
      unsigned long long u = 0, n = 0, s = 0, i = 0;
      sscanf(st.c_str() + p + key.size(), "%llu %llu %llu %llu", &u, &n, &s,
             &i);
      t.user = u;
      t.nice = n;
      t.system = s;
      t.idle = i;
    }

    rows.push_back(t);
  }
#else
  rows.push_back(mrun_cpu_ticks{0, 0, 0, 0});
#endif
  size_t n = std::min<size_t>(rows.size(), size / sizeof(mrun_cpu_ticks));
  return machine.mem().store(buf, rows.data(), n * sizeof(mrun_cpu_ticks))
             ? (int64_t)n
             : -1;
}
