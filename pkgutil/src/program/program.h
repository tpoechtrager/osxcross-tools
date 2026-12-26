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
 *  exception for OpenSSL; see pkgutil/COPYING.                        *
 ***********************************************************************/

#ifndef PKGUTIL_PROGRAM_PROGRAM_H
#define PKGUTIL_PROGRAM_PROGRAM_H

#include <ostream>
#include <string>
#include <vector>

namespace program {

// Runs pkgutil with the arguments after the program name and returns the
// exit status: 0 if every command succeeded, 1 for a failure or an unusable
// package, 2 if nothing failed but a command needs the receipt database of
// an installed macOS or is not implemented. The results go to 'out', the
// messages of failures to 'err', as Apple's pkgutil writes them.
int run(const std::vector<std::string> &args, std::ostream &out,
        std::ostream &err);

} // namespace program

#endif // PKGUTIL_PROGRAM_PROGRAM_H
