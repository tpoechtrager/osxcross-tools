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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_SYSTEM_CPU_INFO_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_SYSTEM_CPU_INFO_H

// The CPUs that the program sees.

#include <cstdint>

class Machine;
struct mrun_sysinfo_host;

// The members of 'h' about the CPUs.
void describeCpus(Machine &machine, mrun_sysinfo_host &h);
// One performance level of all CPUs and a cache line of 64 bytes where
// describeCpus() found none.
void defaultCpus(mrun_sysinfo_host &h);
// mrun_cpu_ticks of each CPU to 'buf'. Returns their number or -1.
int64_t cpuTicks(Machine &machine, uint64_t buf, uint64_t size);

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_SYSTEM_CPU_INFO_H
