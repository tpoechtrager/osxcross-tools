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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_SYSTEM_HOST_MATH_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_SYSTEM_HOST_MATH_H

// The math functions and gmtime of the host for the program.

#include <cstdint>

class Memory;

// The function 'op' of the two doubles at 'buf'; the result goes to the first.
// Returns 0 or an errno of Darwin.
int64_t hostMath(Memory &m, uint64_t op, uint64_t buf);
// gmtime of the 64-bit time at 'stampAt' as eight 32-bit words at 'out'.
// Returns 0 or an errno of Darwin.
int64_t hostGmtime(Memory &m, uint64_t stampAt, uint64_t out);

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_SYSTEM_HOST_MATH_H
