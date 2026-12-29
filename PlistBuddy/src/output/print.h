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

#ifndef OSXCROSS_PLISTBUDDY_OUTPUT_PRINT_H
#define OSXCROSS_PLISTBUDDY_OUTPUT_PRINT_H

#include <string>

#include "common/base/plist/plist.h"

namespace output {

// A value as Print shows it, without a line break at the end. Strings and data
// are written as they are.
std::string print(const plist::Value &value);

} // namespace output

#endif // OSXCROSS_PLISTBUDDY_OUTPUT_PRINT_H
