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

#ifndef OSXCROSS_DISKUTIL_FORWARD_FORWARD_H
#define OSXCROSS_DISKUTIL_FORWARD_FORWARD_H

#include <string>
#include <vector>

namespace forward {

// Replaces this process with the program 'tool' and the arguments 'args'.
// Returns only if that fails, also if 'tool' is this program.
void passOn(const std::string &tool, const std::vector<std::string> &args,
            std::string &error);

} // namespace forward

#endif // OSXCROSS_DISKUTIL_FORWARD_FORWARD_H
