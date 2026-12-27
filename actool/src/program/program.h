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
 *  exception for OpenSSL; see actool/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_ACTOOL_PROGRAM_PROGRAM_H
#define OSXCROSS_ACTOOL_PROGRAM_PROGRAM_H

// actool: the command line, and the order of reading, compiling and writing.

#include <istream>
#include <ostream>
#include <string>
#include <vector>

namespace program {

// Returns the exit status, 0 or 1. The messages go to 'out', as actool's do.
int run(const std::vector<std::string> &args, std::istream &in,
        std::ostream &out, std::ostream &err);

} // namespace program

#endif // OSXCROSS_ACTOOL_PROGRAM_PROGRAM_H
