/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see ditto/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_DITTO_COPY_COPY_H
#define OSXCROSS_DITTO_COPY_COPY_H

// ditto without -c and -x: copies files and merges directories.

#include "program/console.h"
#include "program/options.h"

namespace copy {

// 'source' without the slashes behind the name of a file, which Apple's tool
// takes too; unchanged for anything else.
std::string getSourcePath(const std::string &source);

void copySources(const program::Options &options, program::Console &console);

} // namespace copy

#endif // OSXCROSS_DITTO_COPY_COPY_H
