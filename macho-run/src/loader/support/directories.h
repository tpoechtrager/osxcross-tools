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

#ifndef OSXCROSS_MACHO_RUN_SUPPORT_DIRECTORIES_H
#define OSXCROSS_MACHO_RUN_SUPPORT_DIRECTORIES_H

// Where the loader finds its own files. main() sets both.

#include <string>

extern std::string machoRunDir; // the macho-run directory
extern std::string runtimeDir;  // its build/macho-runtime/

#endif // OSXCROSS_MACHO_RUN_SUPPORT_DIRECTORIES_H
