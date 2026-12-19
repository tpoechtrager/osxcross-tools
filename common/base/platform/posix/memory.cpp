/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#include "common/base/platform/platform.h"

#include <cstdio>
#include <cstring>

#include <sys/resource.h>
#include <unistd.h>

#if defined(__APPLE__)
#include <mach/mach.h>
#elif defined(__FreeBSD__)
#include <sys/sysctl.h>
#include <sys/types.h>
#elif defined(__OpenBSD__)
#include <sys/sysctl.h>
#include <sys/types.h>
#include <uvm/uvmexp.h>
#endif

namespace platform {

namespace {

#if defined(__linux__)

// The value of a line "Name:   1234 kB" of /proc/meminfo, in bytes; false if
// there is no such line.
bool meminfoValue(const char *text, const char *name, uint64_t &bytes) {
  const size_t length = strlen(name);
  const char *line = text;

  while (line != nullptr && *line != '\0') {
    if (strncmp(line, name, length) == 0 && line[length] == ':') {
      unsigned long long kilobytes = 0;

      if (sscanf(line + length + 1, " %llu", &kilobytes) == 1) {
        bytes = static_cast<uint64_t>(kilobytes) * 1024;
        return true;
      }
    }

    line = strchr(line, '\n');

    if (line != nullptr)
      line++;
  }

  return false;
}

// The text of a file of /proc (it has no size, so it is read in pieces).
bool readProc(const char *path, char *buffer, size_t size) {
  FILE *file = fopen(path, "r");

  if (file == nullptr)
    return false;

  const size_t count = fread(buffer, 1, size - 1, file);
  fclose(file);
  buffer[count] = '\0';
  return count != 0;
}

#endif

} // unnamed namespace

uint64_t getAvailableMemory() {
#if defined(__linux__)
  static char text[8192];
  uint64_t bytes = 0;

  if (!readProc("/proc/meminfo", text, sizeof(text)))
    return 0;

  // MemAvailable includes the page cache that can be freed.
  if (meminfoValue(text, "MemAvailable", bytes))
    return bytes;

  uint64_t free = 0, cached = 0, buffers = 0, reclaimable = 0;

  if (!meminfoValue(text, "MemFree", free))
    return 0;

  meminfoValue(text, "Cached", cached);
  meminfoValue(text, "Buffers", buffers);
  meminfoValue(text, "SReclaimable", reclaimable);
  return free + cached + buffers + reclaimable;
#elif defined(__APPLE__)
  vm_statistics64_data_t info;
  mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
  vm_size_t pageSize = 0;

  if (host_statistics64(mach_host_self(), HOST_VM_INFO64,
                        reinterpret_cast<host_info64_t>(&info),
                        &count) != KERN_SUCCESS ||
      host_page_size(mach_host_self(), &pageSize) != KERN_SUCCESS)
    return 0;

  return (static_cast<uint64_t>(info.free_count) + info.inactive_count +
          info.speculative_count + info.purgeable_count) * pageSize;
#elif defined(__FreeBSD__)
  unsigned int pageSize = 0, freePages = 0, inactive = 0, laundry = 0;
  size_t size = sizeof(unsigned int);

  if (sysctlbyname("vm.stats.vm.v_page_size", &pageSize, &size, nullptr, 0) !=
      0)
    return 0;

  size = sizeof(unsigned int);

  if (sysctlbyname("vm.stats.vm.v_free_count", &freePages, &size, nullptr,
                   0) != 0)
    return 0;

  size = sizeof(unsigned int);
  sysctlbyname("vm.stats.vm.v_inactive_count", &inactive, &size, nullptr, 0);
  size = sizeof(unsigned int);
  sysctlbyname("vm.stats.vm.v_laundry_count", &laundry, &size, nullptr, 0);
  return (static_cast<uint64_t>(freePages) + inactive + laundry) * pageSize;
#elif defined(__OpenBSD__)
  int mib[2] = {CTL_VM, VM_UVMEXP};
  struct uvmexp info;
  size_t size = sizeof(info);

  if (sysctl(mib, 2, &info, &size, nullptr, 0) != 0)
    return 0;

  return (static_cast<uint64_t>(info.free) + info.inactive) * info.pagesize;
#else
  return 0;
#endif
}

uint64_t getProcessMemoryLimit() {
  uint64_t limit = 0;

  if (sizeof(void *) == 4)
    limit = static_cast<uint64_t>(2) << 30;

  // OpenBSD has no RLIMIT_AS.
  const int resources[] = {
#ifdef RLIMIT_AS
      RLIMIT_AS,
#endif
      RLIMIT_DATA};

  for (int resource : resources) {
    struct rlimit value;

    if (getrlimit(resource, &value) != 0 || value.rlim_cur == RLIM_INFINITY)
      continue;

    const uint64_t bytes = static_cast<uint64_t>(value.rlim_cur);

    if (limit == 0 || bytes < limit)
      limit = bytes;
  }

  return limit;
}

} // namespace platform
