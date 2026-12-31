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

#ifndef OSXCROSS_MACHO_RUN_SUPPORT_BUILD_INFO_H
#define OSXCROSS_MACHO_RUN_SUPPORT_BUILD_INFO_H

// The full hash of the commit of this build, "" if unknown, whether tracked
// files had local changes, and the date of the build (YYYY-MM-DD, UTC).
// build-info.sh writes them into build-info.cpp of the build directory.
extern const char *const BuildCommit;
extern const bool BuildModified;
extern const char *const BuildDate;

// The text of --version, on the standard output. It needs neither a program nor
// a runtime.
void printVersion();

#endif // OSXCROSS_MACHO_RUN_SUPPORT_BUILD_INFO_H
