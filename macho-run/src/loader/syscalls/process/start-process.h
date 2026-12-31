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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_PROCESS_START_PROCESS_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_PROCESS_START_PROCESS_H

// What posix_spawn and execve need to start a program.

#include <cstdint>

// Darwin's posix_spawn flags.
enum SpawnFlag : uint32_t {
  SPAWN_RESET_IDS = 0x1,
  SPAWN_SET_PGROUP = 0x2,
  SPAWN_SET_SIG_DEF = 0x4,
  SPAWN_SET_SIG_MASK = 0x8,
  SPAWN_SET_EXEC = 0x40,
  SPAWN_DISABLE_ASLR = 0x100, // private flag of Darwin, accepted and ignored
  SPAWN_SET_SID = 0x400,
  SPAWN_CLOEXEC_DEFAULT = 0x4000,
};

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_PROCESS_START_PROCESS_H
