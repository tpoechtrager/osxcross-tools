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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_FILES_DEVICE_NUMBERS_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_FILES_DEVICE_NUMBERS_H

// Device numbers of the host as Darwin reports them.

#include <cstdint>
#include <sys/stat.h>
#include <sys/types.h>
#ifdef __linux__
#include <sys/sysmacros.h>
#endif

// A Darwin dev_t has 8 bits of major and 24 bits of minor.
inline int64_t darwinDevice(uint64_t host) {
#ifdef __linux__
  return (int64_t)(((uint64_t)major(host) << 24) | (minor(host) & 0xffffff));
#else
  return (int64_t)(host & 0xffffffff);
#endif
}

// The device number of a character device as Darwin reports it in st_rdev: the
// devices that have a fixed number there and the terminals. Other devices keep
// the number of the host.
inline int64_t darwinRdev(uint64_t host, uint32_t mode) {
#ifdef __FreeBSD__
  // st_rdev of a file that is no device is NODEV there, and 0 on Darwin.
  if (!S_ISCHR(mode) && !S_ISBLK(mode))
    return 0;
#endif
#ifdef __linux__
  if ((mode & S_IFMT) == S_IFCHR) {
    unsigned ma = major(host), mi = minor(host);
    int dma = -1, dmi = 0;

    if (ma == 1 && mi == 3) // /dev/null
      dma = 3, dmi = 2;
    else if (ma == 1 && mi == 5) // /dev/zero
      dma = 3, dmi = 3;
    else if (ma == 1 && mi == 8) // /dev/random
      dma = 14, dmi = 0;
    else if (ma == 1 && mi == 9) // /dev/urandom
      dma = 14, dmi = 1;
    else if (ma == 5 && mi == 0) // /dev/tty
      dma = 2, dmi = 0;
    else if (ma == 5 && mi == 1) // /dev/console
      dma = 0, dmi = 0;
    else if (ma == 5 && mi == 2) // /dev/ptmx
      dma = 15, dmi = 0;
    else if (ma >= 136 && ma <= 143) // /dev/pts/N, the ttysNNN of Darwin
      dma = 4, dmi = (int)((ma - 136) * 256 + mi);

    if (dma >= 0)
      return ((int64_t)dma << 24) | dmi;
  }
#endif
  return darwinDevice(host);
}

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_FILES_DEVICE_NUMBERS_H
