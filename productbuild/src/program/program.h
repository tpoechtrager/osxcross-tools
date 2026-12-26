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
 *  exception for OpenSSL; see productbuild/COPYING.                   *
 ***********************************************************************/

#ifndef PRODUCTBUILD_PROGRAM_PROGRAM_H
#define PRODUCTBUILD_PROGRAM_PROGRAM_H

#include <ostream>
#include <string>
#include <vector>

namespace program {

// Runs productbuild with the arguments after the program name and returns the
// exit status: 0, or 1 for every error. The progress goes to 'out' and the
// errors to 'err', both as "productbuild: ..." as Apple's productbuild writes
// them.
int run(const std::vector<std::string> &args, std::ostream &out,
        std::ostream &err);

} // namespace program

#endif // PRODUCTBUILD_PROGRAM_PROGRAM_H
