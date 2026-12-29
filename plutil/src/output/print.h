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
 *  exception for OpenSSL; see plutil/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_PLUTIL_OUTPUT_PRINT_H
#define OSXCROSS_PLUTIL_OUTPUT_PRINT_H

#include <string>

#include "common/base/plist/plist.h"

namespace output {

// The text of -p, for people. It ends with a line break.
std::string print(const plist::Value &value);

} // namespace output

#endif // OSXCROSS_PLUTIL_OUTPUT_PRINT_H
