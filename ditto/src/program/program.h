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

#ifndef OSXCROSS_DITTO_PROGRAM_PROGRAM_H
#define OSXCROSS_DITTO_PROGRAM_PROGRAM_H

#include <istream>
#include <ostream>
#include <string>
#include <vector>

namespace program {

// Runs ditto with the arguments after the program name; 'in' and 'out' are
// the standard input and output, for the archive "-". Returns the exit status.
int run(const std::vector<std::string> &args, std::istream &in,
        std::ostream &out, std::ostream &err);

} // namespace program

#endif // OSXCROSS_DITTO_PROGRAM_PROGRAM_H
