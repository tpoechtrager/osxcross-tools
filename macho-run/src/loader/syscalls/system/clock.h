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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_SYSTEM_CLOCK_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_SYSTEM_CLOCK_H

// The clocks of the host for the program, and what it asks about the host.

#include <cstdint>

class Machine;

// Call::Clock: the time of the clock 'kind' in nanoseconds. False when the host
// cannot tell it.
bool hostClock(Machine &machine, uint64_t kind, uint64_t &ns);
// Call::HOST_INFO(what)
int64_t hostInformation(Machine &machine, uint64_t what);

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_SYSTEM_CLOCK_H
