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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_SYSTEM_SYSTEM_INFO_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_SYSTEM_SYSTEM_INFO_H

// What the program asks about the host and its processes.

#include <cstdint>

class Machine;

// Call::SYS_INFO
int64_t systemInfo(Machine &machine, uint64_t what, uint64_t buf, uint64_t size,
                   uint64_t arg);

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_SYSTEM_SYSTEM_INFO_H
