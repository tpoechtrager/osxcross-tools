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
#include "syscalls/system/cpu-info.h"
#include "syscalls/system/memory-info.h"
#include "syscalls/system/proc-files.h"
#include "syscalls/system/system-info.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <csignal>
#include <sys/resource.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/sysinfo.h>
#endif

namespace {

// What sysinfo(2), or getloadavg, tells: memory, swap and load.
void describeLoad(mrun_sysinfo_host &h) {
#ifdef __linux__
  struct sysinfo si;

  if (sysinfo(&si) == 0) {
    h.memsize = (uint64_t)si.totalram * si.mem_unit;
    h.mem_free = (uint64_t)si.freeram * si.mem_unit;
    h.swap_total = (uint64_t)si.totalswap * si.mem_unit;
    h.swap_used = (uint64_t)(si.totalswap - si.freeswap) * si.mem_unit;

    for (int i = 0; i < 3; i++)
      h.load[i] = (uint64_t)(si.loads[i] * 1000.0 / 65536.0 + 0.5);
  }
#else
  double la[3];

  if (getloadavg(la, 3) == 3)
    for (int i = 0; i < 3; i++)
      h.load[i] = (uint64_t)(la[i] * 1000.0 + 0.5);
#endif
}

// struct mrun_sysinfo_host, or as much of it as fits.
int64_t hostSystemInfo(Machine &machine, uint64_t buf, uint64_t size) {
  mrun_sysinfo_host h;
  memset(&h, 0, sizeof h);
  h.size = sizeof h;
  h.ncpu = 1;
  h.host_ncpu = 1;
  h.physical = 1;
  h.max_proc = 2048;
  h.max_files = 12288;
  snprintf(h.hostname, sizeof h.hostname, "localhost");
  describeCpus(machine, h);
  describeLoad(h);
  describeMemory(h);
#ifdef __linux__
  std::string st = readFile("/proc/stat");
  size_t bt = st.find("\nbtime ");

  if (bt != std::string::npos)
    h.boot_sec = strtoull(st.c_str() + bt + 7, nullptr, 10);

  h.max_proc = readNumber("/proc/sys/kernel/pid_max", h.max_proc);
  h.max_files = readNumber("/proc/sys/fs/file-max", h.max_files);
#endif
  gethostname(h.hostname, sizeof h.hostname - 1);
  defaultCpus(h);
  size_t n = std::min<uint64_t>(size, sizeof h);
  return machine.mem().store(buf, &h, n) ? (int64_t)n : -1;
}

// The times and counters of the loader, which runs the program itself.
void readOwnUsage(mrun_proc_info &p) {
  struct rusage ru;

  if (getrusage(RUSAGE_SELF, &ru) == 0) {
    p.user_us = (uint64_t)ru.ru_utime.tv_sec * 1000000 + ru.ru_utime.tv_usec;
    p.system_us = (uint64_t)ru.ru_stime.tv_sec * 1000000 + ru.ru_stime.tv_usec;
    p.minor_faults = ru.ru_minflt;
    p.major_faults = ru.ru_majflt;
    p.ctx_switches = ru.ru_nvcsw + ru.ru_nivcsw;
  }
}

#ifdef __linux__
// The name, state, times and sizes of a process from /proc/<pid>/stat. Sets
// 'start', in clock ticks after the boot, and 'rss' in pages. False when there
// is no such process.
bool readStat(Machine &machine, pid_t pid, bool self, mrun_proc_info &p,
              unsigned long long &start, long &rss) {
  std::string stat = readFile("/proc/" + std::to_string(pid) + "/stat");
  size_t lp = stat.find('(');
  size_t rp = stat.rfind(')');

  if (lp == std::string::npos || rp == std::string::npos || rp < lp)
    return false;

  snprintf(p.comm, sizeof p.comm, "%s",
           stat.substr(lp + 1, rp - lp - 1).c_str());

  // the name of the program, not that of the loader
  if (self) {
    const std::string &program = machine.options().program;
    size_t slash = program.rfind('/');
    snprintf(p.comm, 17, "%s",
             program.c_str() + (slash == std::string::npos ? 0 : slash + 1));
  }

  char state = '?';
  long ppid = 0, nice = 0, threads = 1;
  unsigned long long vsize = 0, minflt = 0, majflt = 0, utime = 0, stime = 0;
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
  p.ppid = self ? (uint64_t)getppid() : (uint64_t)ppid;
  p.nice = (uint64_t)(nice + 0x100);
  p.threads = (uint64_t)threads;
  p.vsize = vsize;
  return true;
}

// 'rss' is what /proc/<pid>/stat said, in pages.
void readResidentSize(pid_t pid, long rss, mrun_proc_info &p) {
  // The rss of /proc/<pid>/stat is 0 for some processes (the helper of
  // --native); statm has the pages.
  unsigned long long vm = 0, res = (unsigned long long)rss;
  sscanf(readFile("/proc/" + std::to_string(pid) + "/statm").c_str(),
         "%llu %llu", &vm, &res);
  p.rss = res * (uint64_t)sysconf(_SC_PAGESIZE);
}

// The start time and the ids of the user and group.
void readStartAndIds(pid_t pid, unsigned long long start, mrun_proc_info &p) {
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
}
#endif

// struct mrun_proc_info of the program ('self') or of the host process 'arg'.
int64_t processInfo(Machine &machine, bool self, uint64_t arg, uint64_t buf,
                    uint64_t size) {
  mrun_proc_info p;
  memset(&p, 0, sizeof p);
  // The program runs in the loader, or in the helper process of --native.
  pid_t pid =
      self ? (machine.cpu().hostPid() ? machine.cpu().hostPid() : getpid())
           : (pid_t)(int32_t)arg;

  if (size < sizeof p)
    return -1;

  if (self && !machine.cpu().hostPid())
    readOwnUsage(p);

#ifdef __linux__
  unsigned long long start = 0;
  long rss = 0;

  if (!readStat(machine, pid, self, p, start, rss))
    return -1;

  readResidentSize(pid, rss, p);
  readStartAndIds(pid, start, p);
#else
  if (!self && kill(pid, 0) != 0)
    return -1;

  p.threads = 1;
  p.ppid = self ? (uint64_t)getppid() : 0;
  p.uid = getuid();
  p.gid = getgid();
  p.state = 'R';
  p.nice = 0x100;
  snprintf(p.comm, sizeof p.comm, "macho-run");
#endif
  return machine.mem().store(buf, &p, sizeof p) ? (int64_t)sizeof p : -1;
}

} // namespace

// Call::SYS_INFO(what, buffer, size, arg): see
// macho-runtime/include/mrun-sysinfo.h.
int64_t systemInfo(Machine &machine, uint64_t what, uint64_t buf, uint64_t size,
                   uint64_t arg) {
  if (what == MRUN_SYSINFO_OS_VERSION) {
    const uint64_t version = machine.options().osVersion;

    if (size < sizeof version)
      return -1;

    return machine.mem().store(buf, &version, sizeof version)
               ? (int64_t)sizeof version
               : -1;
  }

  if (what == MRUN_SYSINFO_HOST)
    return hostSystemInfo(machine, buf, size);

  if (what == MRUN_SYSINFO_CPU_TICKS)
    return cpuTicks(machine, buf, size);

  if (what == MRUN_SYSINFO_SELF || what == MRUN_SYSINFO_PROC)
    return processInfo(machine, what == MRUN_SYSINFO_SELF, arg, buf, size);

  return -1;
}
