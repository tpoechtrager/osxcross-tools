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

#ifndef OSXCROSS_MACHO_RUN_DRIVER_OPTIONS_H
#define OSXCROSS_MACHO_RUN_DRIVER_OPTIONS_H

// The command line and the environment of the loader.

#include "core/options.h"

// The options of a run from the command line of macho-run, or of macho-binfmt
// when argv[0] has that name, and from the MACHO_RUN_ variables. Also replaces
// a script by its interpreter and chooses the mode (selectMode). Does not
// return for --help, --version or a wrong command line, or when the program is
// not a Mach-O file.
Options parseOptions(int argc, char **argv);

#endif // OSXCROSS_MACHO_RUN_DRIVER_OPTIONS_H
