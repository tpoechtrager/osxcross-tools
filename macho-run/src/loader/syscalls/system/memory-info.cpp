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

// What the host says about its memory.
#include "../../../macho-runtime/include/mrun-sysinfo.h"
#include "support/own-descriptors.h"
#include "syscalls/system/memory-info.h"
#include "syscalls/system/proc-files.h"
#include <cstdio>
#include <unistd.h>
#ifdef __APPLE__
#include <sys/sysctl.h>
#endif

// MEM_AVAILABLE of the host (it counts the page cache that can be freed). Where
// there is no /proc/meminfo, the pages that sysconf reports as free, or half of
// the physical memory.
int64_t availableMemory() {
#ifdef __linux__
  LoaderFdLimit raised;
  FILE *f = fopen("/proc/meminfo", "r");

  if (f) {
    char line[128];
    unsigned long long kb;

    while (fgets(line, sizeof line, f)) {
      if (sscanf(line, "MemAvailable: %llu kB", &kb) == 1) {
        fclose(f);
        return (int64_t)(kb * 1024);
      }
    }

    fclose(f);
  }
#endif
  long page = sysconf(_SC_PAGESIZE);

  if (page <= 0)
    page = 4096;

#ifdef _SC_AVPHYS_PAGES
  long pages = sysconf(_SC_AVPHYS_PAGES);

  if (pages > 0)
    return (int64_t)pages * page;
#endif
#ifdef _SC_PHYS_PAGES
  long phys = sysconf(_SC_PHYS_PAGES);

  if (phys > 0)
    return (int64_t)phys / 2 * page;
#endif
  return 1ll << 30;
}

void describeMemory(mrun_sysinfo_host &h) {
#ifdef __linux__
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
#elif defined(__APPLE__)
  uint64_t mem = 0;
  size_t len = sizeof mem;

  if (sysctlbyname("hw.memsize", &mem, &len, nullptr, 0) == 0)
    h.memsize = mem;
#else
  (void)h;
#endif
}
