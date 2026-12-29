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

#ifndef OSXCROSS_PLUTIL_OUTPUT_RAW_H
#define OSXCROSS_PLUTIL_OUTPUT_RAW_H

#include <string>

#include "common/base/plist/plist.h"

namespace output {

// The text of -extract and -convert raw, without a line break at the end: the
// value of a scalar, the keys of a dictionary one per line, the number of
// elements of an array, data as base64. False for a value that raw cannot
// show.
bool raw(const plist::Value &value, std::string &text);

// The name of the type, as -type and -expect use it; empty for none.
std::string getTypeName(const plist::Value &value);

} // namespace output

#endif // OSXCROSS_PLUTIL_OUTPUT_RAW_H
