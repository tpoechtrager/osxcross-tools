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

#ifndef OSXCROSS_PLUTIL_OUTPUT_ORDER_H
#define OSXCROSS_PLUTIL_OUTPUT_ORDER_H

// The order of keys in the output of -r, -p, raw, swift and objc (measured
// with plutil of macOS 27): without regard to case, runs of digits as
// numbers, "_" before "-" before "." before the other punctuation and symbols,
// those before digits and letters. Accented letters follow the plain one, a
// lower case letter the upper case one, and leading zeros count last. Latin
// letters, also the full width and mathematical ones, are letters; characters
// of other scripts are ordered by code point.

#include <cstddef>
#include <stdint.h>
#include <string>
#include <vector>

#include "common/base/plist/plist.h"

namespace output {

// The code point at pos of UTF-8 text; pos moves behind it.
uint32_t decodeUTF8(const std::string &text, size_t &pos);

bool lessKey(const std::string &a, const std::string &b);

// The indexes of the keys of a dictionary in the order of lessKey().
std::vector<size_t> sortKeys(const plist::Value &dict);

} // namespace output

#endif // OSXCROSS_PLUTIL_OUTPUT_ORDER_H
