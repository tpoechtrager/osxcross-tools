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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_COMMON_BASE_PLIST_CONVERT_H
#define OSXCROSS_COMMON_BASE_PLIST_CONVERT_H

// Conversion from JSON and the text of numbers in property lists.

#include <string>

#include "common/base/plist/plist.h"

namespace plist {

// The text of every number and date as CoreFoundation writes it: integers in
// decimal without "+" and leading zeros, reals with "%.17g", "0.0" or "-0.0"
// for zero, "+infinity", "-infinity" and "nan", dates normalized. The texts
// must be valid ones.
void canonicalize(Value &value);

// JSON as plutil reads it: RFC 8259, also with comments and with a comma
// after the last member or element. null is a NONE value, a number with a
// fraction, an exponent or outside of the range of 64 bits a REAL. Numbers are
// canonical. On an error, resets value to NONE and sets error.
bool parseJSON(const std::string &text, Value &value, std::string &error);

} // namespace plist

#endif // OSXCROSS_COMMON_BASE_PLIST_CONVERT_H
