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
 *  exception for OpenSSL; see notarytool/COPYING.                     *
 ***********************************************************************/

#ifndef OSXCROSS_NOTARYTOOL_PROGRAM_PROGRAM_H
#define OSXCROSS_NOTARYTOOL_PROGRAM_PROGRAM_H

#include <ostream>
#include <string>
#include <vector>

#include "common/codesign/verify/cms.h"

namespace program {

// Runs notarytool with the arguments after the program name and returns the
// exit status: 0 if nothing is wrong, 1 for errors that the check found, 2 for
// wrong arguments, files that cannot be read and commands that do not exist
// here. 'isAppleRoot' is for tests with certificates of their own.
int run(const std::vector<std::string> &args, std::ostream &out,
        std::ostream &err,
        const verify::RootPredicate &isAppleRoot = requirements::isAppleRoot);

} // namespace program

#endif // OSXCROSS_NOTARYTOOL_PROGRAM_PROGRAM_H
