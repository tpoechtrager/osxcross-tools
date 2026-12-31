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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_SYSTEM_DYLD_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_SYSTEM_DYLD_H

// dlopen and friends of the program.

#include <cstdint>

class Machine;

// Call::Dyld with the request at 'req'. Returns what dyld.cpp describes.
int64_t dyldCall(Machine &machine, uint64_t req);

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_SYSTEM_DYLD_H
