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
 *  exception for OpenSSL; see diskutil/COPYING.                       *
 ***********************************************************************/

#ifndef OSXCROSS_DISKUTIL_PROGRAM_PROGRAM_H
#define OSXCROSS_DISKUTIL_PROGRAM_PROGRAM_H

#include <ostream>
#include <string>
#include <vector>

namespace program {

// Runs diskutil with the arguments after the program name; the exit status.
// 'systemTool' is Apple's diskutil, which gets the commands that are not
// ours; "" where there is none.
int run(const std::vector<std::string> &args, const std::string &systemTool,
        std::ostream &out, std::ostream &err);

} // namespace program

#endif // OSXCROSS_DISKUTIL_PROGRAM_PROGRAM_H
