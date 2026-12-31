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

#ifndef OSXCROSS_MACHO_RUN_SUPPORT_PROCESS_TIMES_H
#define OSXCROSS_MACHO_RUN_SUPPORT_PROCESS_TIMES_H

// The CPU time of another process, read from the host while it still exists.

#include <sys/time.h>
#include <cstdint>

#ifdef __linux__
#include "support/own-descriptors.h"
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>
#endif

// Adds the user and system time of the process PID in microseconds, from
// /proc/<pid>/stat (clock ticks). Adds nothing when that cannot be read, and
// nothing on other hosts than Linux.
inline void addProcessTimes(int pid, uint64_t &user, uint64_t &system) {
#ifdef __linux__
  char path[64], buf[1024];
  snprintf(path, sizeof path, "/proc/%d/stat", pid);
  LoaderFdLimit raised;
  int fd = open(path, O_RDONLY | O_CLOEXEC);
  ssize_t n = fd >= 0 ? read(fd, buf, sizeof buf - 1) : -1;

  if (fd >= 0)
    close(fd);

  const char *p = n > 0 ? (buf[n] = 0, strrchr(buf, ')')) : nullptr;
  unsigned long long utime = 0, stime = 0;
  const long tick = sysconf(_SC_CLK_TCK);

  // After the name: state, then fields 4 to 13, then utime and stime (fields 14
  // and 15).
  if (p && tick > 0 &&
      sscanf(p + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %llu %llu",
             &utime, &stime) == 2) {
    user += utime * 1000000 / (uint64_t)tick;
    system += stime * 1000000 / (uint64_t)tick;
  }
#else
  (void)pid;
  (void)user;
  (void)system;
#endif
}

// Adds 'us' microseconds to 't'.
inline void addTime(struct timeval &t, uint64_t us) {
  const struct timeval add = {(time_t)(us / 1000000),
                              (suseconds_t)(us % 1000000)};
  timeradd(&t, &add, &t);
}

#endif // OSXCROSS_MACHO_RUN_SUPPORT_PROCESS_TIMES_H
