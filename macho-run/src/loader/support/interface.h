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

#ifndef OSXCROSS_MACHO_RUN_SUPPORT_INTERFACE_H
#define OSXCROSS_MACHO_RUN_SUPPORT_INTERFACE_H

// The check that the loader, the native helper and the runtime belong
// together: each carries an interface number.

#include <string>

// Throws unless NUMBER is MACHO_RUN_INTERFACE
// (macho-runtime/include/mrun-interface.h). PATH is the native helper or the
// runtime, NUMBER its interface number, -1 if it has none. PART names it in the
// message, REBUILD is the make target that builds it.
void checkInterface(const std::string &path, long long number, const char *part,
                    const char *rebuild);

#endif // OSXCROSS_MACHO_RUN_SUPPORT_INTERFACE_H
