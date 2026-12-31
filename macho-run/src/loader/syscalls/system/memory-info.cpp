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

#include "support/own-descriptors.h"
#include "syscalls/system/memory-info.h"
#include <cstdio>
#include <unistd.h>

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
