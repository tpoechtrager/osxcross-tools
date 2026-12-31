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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_MEMORY_MAP_FLAGS_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_MEMORY_MAP_FLAGS_H

// The flags of Darwin's mmap, which mmap.cpp and memory-calls.cpp read.

#include <cstdint>

// <sys/mman.h> of Darwin.
enum MapFlag : uint64_t {
  DARWIN_MAP_SHARED = 0x1,
  DARWIN_MAP_PRIVATE = 0x2,
  DARWIN_MAP_FIXED = 0x10,
  DARWIN_MAP_ANON = 0x1000
};

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_MEMORY_MAP_FLAGS_H
