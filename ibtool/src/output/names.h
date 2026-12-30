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
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_IBTOOL_OUTPUT_NAMES_H
#define OSXCROSS_IBTOOL_OUTPUT_NAMES_H

// File names that come from outside.

#include <string>

namespace output {

// Whether 'name' can be the name of a file in a folder: not empty, without
// '/', '\' and NUL and without a leading dot.
bool isFileName(const std::string &name);

// "Main" of "a/Main.storyboard".
std::string getStem(const std::string &path);

} // namespace output

#endif // OSXCROSS_IBTOOL_OUTPUT_NAMES_H
