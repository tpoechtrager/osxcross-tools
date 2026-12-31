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

#ifndef OSXCROSS_MACHO_RUN_DRIVER_MODE_H
#define OSXCROSS_MACHO_RUN_DRIVER_MODE_H

// Whether a program runs natively or under Unicorn.

#include "core/options.h"

// Sets O.native or O.dynarmic for O.program, and O.cpu if --cpu did not. Says
// why a program runs under Unicorn or dynarmic that nobody asked for with
// --unicorn or --dynarmic. OPTION: the first option that needs Unicorn (--gdb,
// ...), or null.
void selectMode(Options &o, const char *option);

#endif // OSXCROSS_MACHO_RUN_DRIVER_MODE_H
