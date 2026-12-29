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
 *  exception for OpenSSL; see PlistBuddy/COPYING.                     *
 ***********************************************************************/

#ifndef OSXCROSS_PLISTBUDDY_PROGRAM_PROGRAM_H
#define OSXCROSS_PLISTBUDDY_PROGRAM_PROGRAM_H

#include <iosfwd>
#include <string>
#include <vector>

namespace program {

// PlistBuddy with the arguments of main(), without its name. Returns the exit
// status.
int run(const std::vector<std::string> &args, std::istream &in,
        std::ostream &out, std::ostream &err);

} // namespace program

#endif // OSXCROSS_PLISTBUDDY_PROGRAM_PROGRAM_H
