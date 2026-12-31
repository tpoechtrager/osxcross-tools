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

// Call::SYS_INFO: what the host knows about itself, for the sysctl and Mach
// host calls of the C library. Linux reads /proc and /sys; other hosts fill
// what POSIX offers and leave the rest 0.
#include "../../../macho-runtime/include/mrun-sysinfo.h"
#include "core/machine.h"
#include "support/own-descriptors.h"
#include "syscalls/syscalls.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <map>
#include <string>
#include <vector>
#include <csignal>
#include <sys/resource.h>
#include <unistd.h>
#ifdef __linux__
#include <sched.h>
#include <sys/auxv.h>
#include <sys/sysinfo.h>
#endif
#ifdef __APPLE__
#include <sys/sysctl.h>
#endif

namespace {

#ifdef __linux__
std::string readFile(const std::string &path) {
  std::string s;
  LoaderFdLimit raised;
  FILE *f = fopen(path.c_str(), "r");

  if (!f)
    return s;

  char buf[4096];
  size_t n;

  while ((n = fread(buf, 1, sizeof buf, f)) > 0 && s.size() < (1u << 20))
    s.append(buf, n);

  fclose(f);
  return s;
}

// A file about the CPUs that does not change while the program runs. A host
// with many CPUs has hundreds of them, and a program may ask with every sysctl.
// Called with the lock of the loader.
const std::string &constantFile(const std::string &path) {
  static std::map<std::string, std::string> files;
  auto it = files.find(path);

  if (it == files.end())
    it = files.emplace(path, readFile(path)).first;

  return it->second;
}

uint64_t constantNumber(const std::string &path) {
  return strtoull(constantFile(path).c_str(), nullptr, 10);
}

uint64_t readNumber(const std::string &path, uint64_t def = 0) {
  std::string s = readFile(path);
  return s.empty() ? def : strtoull(s.c_str(), nullptr, 10);
}

// The value of "Key:   123 kB" in /proc/meminfo style text, in bytes.
uint64_t keyKb(const std::string &text, const char *key) {
  std::string k = std::string("\n") + key + ":";
  size_t p = text.find(k);

  if (p == std::string::npos) {
    if (text.compare(0, k.size() - 1, k.c_str() + 1) != 0)
      return 0;

    p = 0;
  }

  return strtoull(text.c_str() + p + k.size(), nullptr, 10) * 1024;
}

uint64_t vmstat(const std::string &text, const char *key) {
  std::string k = std::string(key) + " ";

  if (text.compare(0, k.size(), k) == 0)
    return strtoull(text.c_str() + k.size(), nullptr, 10);

  size_t p = text.find("\n" + k);
  return p == std::string::npos
             ? 0
             : strtoull(text.c_str() + p + 1 + k.size(), nullptr, 10);
}

// "0-3,6,8-9" as a list of CPU numbers.
std::vector<int> parseList(const std::string &s) {
  std::vector<int> v;
  const char *p = s.c_str();

  while (*p) {
    char *e;
    long a = strtol(p, &e, 10);

    if (e == p) {
      p++;
      continue;
    }

    long b = a;
    p = e;

    if (*p == '-') {
      b = strtol(p + 1, &e, 10);
      p = e;
    }

    for (long i = a; i <= b && v.size() < 4096; i++)
      v.push_back((int)i);
  }

  return v;
}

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

// Call::SYS_INFO(what, buffer, size, arg): see
// macho-runtime/include/mrun-sysinfo.h.
void Syscalls::sysSysInfo(uint64_t what, uint64_t buf, uint64_t size) {
  Memory &m = machine.mem();
  const uint64_t arg = machine.reg(Reg::ARG3);
  const int64_t fail = -1;

  if (what == MRUN_SYSINFO_OS_VERSION) {
    const uint64_t version = machine.options().osVersion;

    if (size < sizeof version) {
      machine.setRet(fail);
      return;
    }

    machine.setRet(m.store(buf, &version, sizeof version)
                       ? (int64_t)sizeof version
                       : fail);
    return;
  }

  if (what == MRUN_SYSINFO_HOST) {
    mrun_sysinfo_host h;
    memset(&h, 0, sizeof h);
    h.size = sizeof h;
    h.ncpu = 1;
    h.host_ncpu = 1;
    h.physical = 1;
    h.max_proc = 2048;
    h.max_files = 12288;
    snprintf(h.hostname, sizeof h.hostname, "localhost");
#ifdef __linux__
    std::vector<int> cpus = usableCpus(machine);
    h.ncpu = cpus.size();
    h.host_ncpu = std::max<long>(1, sysconf(_SC_NPROCESSORS_ONLN));
    h.physical = countCores(cpus);
    struct sysinfo si;

    if (sysinfo(&si) == 0) {
      h.memsize = (uint64_t)si.totalram * si.mem_unit;
      h.mem_free = (uint64_t)si.freeram * si.mem_unit;
      h.swap_total = (uint64_t)si.totalswap * si.mem_unit;
      h.swap_used = (uint64_t)(si.totalswap - si.freeswap) * si.mem_unit;

      for (int i = 0; i < 3; i++)
        h.load[i] = (uint64_t)(si.loads[i] * 1000.0 / 65536.0 + 0.5);
    }

    std::string mi = readFile("/proc/meminfo");
    h.mem_avail = keyKb(mi, "MemAvailable");
    h.mem_free = keyKb(mi, "MemFree") ? keyKb(mi, "MemFree") : h.mem_free;
    h.mem_active = keyKb(mi, "Active");
    h.mem_inactive = keyKb(mi, "Inactive");
    h.mem_wired = keyKb(mi, "Unevictable") + keyKb(mi, "KernelStack") +
                  keyKb(mi, "PageTables") + keyKb(mi, "Slab");
    std::string vs = readFile("/proc/vmstat");
    h.faults = vmstat(vs, "pgfault");
    h.pageins = vmstat(vs, "pgpgin") / 4;
    h.pageouts = vmstat(vs, "pgpgout") / 4;
    h.swapins = vmstat(vs, "pswpin");
    h.swapouts = vmstat(vs, "pswpout");
    std::string st = readFile("/proc/stat");
    size_t bt = st.find("\nbtime ");

    if (bt != std::string::npos)
      h.boot_sec = strtoull(st.c_str() + bt + 7, nullptr, 10);

    h.cpu_freq = maxCpuFreqHz(cpus);
    int c0 = cpus[0];
    h.l1i = cacheSize(c0, 1, "Instruction");
    h.l1d = cacheSize(c0, 1, "Data");
    h.l2 = cacheSize(c0, 2, "Unified");
    h.l3 = cacheSize(c0, 3, "Unified");
    h.cacheline =
        constantNumber("/sys/devices/system/cpu/cpu" + std::to_string(c0) +
                       "/cache/index0/coherency_line_size");
    h.max_proc = readNumber("/proc/sys/kernel/pid_max", h.max_proc);
    h.max_files = readNumber("/proc/sys/fs/file-max", h.max_files);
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
    uint64_t mem = 0;
    size_t len = sizeof mem;

    if (sysctlbyname("hw.memsize", &mem, &len, nullptr, 0) == 0)
      h.memsize = mem;

    len = sizeof h.cpu_brand;
    sysctlbyname("machdep.cpu.brand_string", h.cpu_brand, &len, nullptr, 0);
#endif
    double la[3];

    if (getloadavg(la, 3) == 3)
      for (int i = 0; i < 3; i++)
        h.load[i] = (uint64_t)(la[i] * 1000.0 + 0.5);
#endif
    if (!machine.options().native) {
      h.hwcap = machine.options().dynarmic ? DynarmicHwcap : UnicornHwcap;
      h.hwcap2 = 0;
      snprintf(h.cpu_brand, sizeof h.cpu_brand, "%s %s",
               machine.options().dynarmic ? "dynarmic" : "Unicorn",
               machine.options().cpu.c_str());
    }

    gethostname(h.hostname, sizeof h.hostname - 1);

    if (!h.perf[0].logical) {
      h.nperflevels = 1;
      h.perf[0].logical = h.ncpu;
      h.perf[0].physical = h.physical;
      snprintf(h.perf[0].name, sizeof h.perf[0].name, "Performance");
    }

    if (!h.cacheline)
      h.cacheline = 64;

    size_t n = std::min<uint64_t>(size, sizeof h);
    machine.setRet(m.store(buf, &h, n) ? (int64_t)n : fail);
    return;
  }

  if (what == MRUN_SYSINFO_CPU_TICKS) {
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
    machine.setRet(m.store(buf, rows.data(), n * sizeof(mrun_cpu_ticks))
                       ? (int64_t)n
                       : fail);
    return;
  }

  if (what == MRUN_SYSINFO_SELF || what == MRUN_SYSINFO_PROC) {
    mrun_proc_info p;
    memset(&p, 0, sizeof p);
    // The guest runs in the loader, or in the helper process of --native.
    pid_t pid =
        what == MRUN_SYSINFO_SELF
            ? (machine.cpu().hostPid() ? machine.cpu().hostPid() : getpid())
            : (pid_t)(int32_t)arg;

    if (size < sizeof p) {
      machine.setRet(fail);
      return;
    }

    if (what == MRUN_SYSINFO_SELF && !machine.cpu().hostPid()) {
      struct rusage ru;

      if (getrusage(RUSAGE_SELF, &ru) == 0) {
        p.user_us =
            (uint64_t)ru.ru_utime.tv_sec * 1000000 + ru.ru_utime.tv_usec;
        p.system_us =
            (uint64_t)ru.ru_stime.tv_sec * 1000000 + ru.ru_stime.tv_usec;
        p.minor_faults = ru.ru_minflt;
        p.major_faults = ru.ru_majflt;
        p.ctx_switches = ru.ru_nvcsw + ru.ru_nivcsw;
      }
    }

#ifdef __linux__
    std::string stat = readFile("/proc/" + std::to_string(pid) + "/stat");
    size_t lp = stat.find('(');
    size_t rp = stat.rfind(')');

    if (lp == std::string::npos || rp == std::string::npos || rp < lp) {
      machine.setRet(fail);
      return;
    }

    snprintf(p.comm, sizeof p.comm, "%s",
             stat.substr(lp + 1, rp - lp - 1).c_str());

    // the name of the guest program, not that of the loader
    if (what == MRUN_SYSINFO_SELF) {
      const std::string &program = machine.options().program;
      size_t slash = program.rfind('/');
      snprintf(p.comm, 17, "%s",
               program.c_str() + (slash == std::string::npos ? 0 : slash + 1));
    }

    char state = '?';
    long ppid = 0, nice = 0, threads = 1;
    unsigned long long start = 0, vsize = 0, minflt = 0, majflt = 0, utime = 0,
                       stime = 0;
    long rss = 0;
    // After the command: state ppid pgrp session tty tpgid flags minflt cminflt
    // majflt cmajflt utime stime cutime cstime priority nice threads
    // itrealvalue starttime vsize rss
    sscanf(stat.c_str() + rp + 2,
           "%c %ld %*d %*d %*d %*d %*u %llu %*u %llu %*u %llu %llu %*d %*d %*d "
           "%ld %ld %*d %llu %llu %ld",
           &state, &ppid, &minflt, &majflt, &utime, &stime, &nice, &threads,
           &start, &vsize, &rss);
    long tick = sysconf(_SC_CLK_TCK) > 0 ? sysconf(_SC_CLK_TCK) : 100;

    // not from getrusage: another process, or the helper of --native
    if (!p.user_us && !p.system_us) {
      p.user_us = utime * 1000000ull / (unsigned long long)tick;
      p.system_us = stime * 1000000ull / (unsigned long long)tick;
      p.minor_faults = minflt;
      p.major_faults = majflt;
    }
    p.state = (unsigned char)state;
    // the helper's parent is the loader
    p.ppid = what == MRUN_SYSINFO_SELF ? (uint64_t)getppid() : (uint64_t)ppid;
    p.nice = (uint64_t)(nice + 0x100);
    p.threads = (uint64_t)threads;
    p.vsize = vsize;
    // The rss of /proc/<pid>/stat is 0 for some processes (the helper of
    // --native); statm has the pages.
    unsigned long long vm = 0, res = (unsigned long long)rss;
    sscanf(readFile("/proc/" + std::to_string(pid) + "/statm").c_str(),
           "%llu %llu", &vm, &res);
    p.rss = res * (uint64_t)sysconf(_SC_PAGESIZE);
    long hz = sysconf(_SC_CLK_TCK);
    std::string cpustat = readFile("/proc/stat");
    size_t bt = cpustat.find("\nbtime ");

    if (bt != std::string::npos && hz > 0) {
      p.start_sec = strtoull(cpustat.c_str() + bt + 7, nullptr, 10) +
                    start / (unsigned long long)hz;
    }

    std::string status = readFile("/proc/" + std::to_string(pid) + "/status");
    size_t up2 = status.find("\nUid:");

    if (up2 != std::string::npos)
      p.uid = strtoull(status.c_str() + up2 + 5, nullptr, 10);

    size_t gp = status.find("\nGid:");

    if (gp != std::string::npos)
      p.gid = strtoull(status.c_str() + gp + 5, nullptr, 10);
#else
    if (what == MRUN_SYSINFO_PROC && kill(pid, 0) != 0) {
      machine.setRet(fail);
      return;
    }

    p.threads = 1;
    p.ppid = what == MRUN_SYSINFO_SELF ? (uint64_t)getppid() : 0;
    p.uid = getuid();
    p.gid = getgid();
    p.state = 'R';
    p.nice = 0x100;
    snprintf(p.comm, sizeof p.comm, "macho-run");
#endif
    machine.setRet(m.store(buf, &p, sizeof p) ? (int64_t)sizeof p : fail);
    return;
  }

  machine.setRet(fail);
}
