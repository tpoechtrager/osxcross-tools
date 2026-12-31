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

#include <string>

// The directory for Mach IPC between the processes of a run
// (syscalls/mach.cpp).
const std::string &machSessionDir();
// Removes the directory if this process picked it. Called when macho-run ends.
void machSessionCleanup();
// Whether this process has picked the directory: it is the first one of the
// run.
bool ownsMachSession();

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_SYSTEM_MACH_SESSION_H
