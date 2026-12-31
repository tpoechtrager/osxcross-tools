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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_SYSTEM_MACH_SESSION_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_SYSTEM_MACH_SESSION_H

#include <cstdint>
#include <string>

class Machine;

// The directory for Mach IPC between the processes of a run
// (mach-session.cpp).
const std::string &machSessionDir();
// Removes the directory if this process picked it. Called when macho-run ends.
void machSessionCleanup();
// Whether this process has picked the directory: it is the first one of the
// run.
bool ownsMachSession();
// Call::MACH_SESSION(buf, size): the path of the directory, without a
// terminating 0. Returns its length or -errno.
int64_t machSessionPath(Machine &machine, uint64_t buf, uint64_t size);

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_SYSTEM_MACH_SESSION_H
