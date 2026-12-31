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

#ifndef OSXCROSS_MACHO_RUN_CORE_RUNTIME_CHOICE_H
#define OSXCROSS_MACHO_RUN_CORE_RUNTIME_CHOICE_H

// What to say about a runtime (a directory of build/macho-runtime/) that is not
// there.

#include <string>

// The platform of the runtime DIR without a platform in its name, or of
// i386-macos.
std::string runtimePlatform(const std::string &dir);
// How to get the runtime DIR: the make command, or in a release package, which
// has no sources, that it is not part of it.
std::string runtimeRemedy(const std::string &dir);

#endif // OSXCROSS_MACHO_RUN_CORE_RUNTIME_CHOICE_H
