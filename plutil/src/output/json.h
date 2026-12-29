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
 *  exception for OpenSSL; see plutil/COPYING.                   *
 ***********************************************************************/

#ifndef OSXCROSS_PLUTIL_OUTPUT_JSON_H
#define OSXCROSS_PLUTIL_OUTPUT_JSON_H

#include <string>

#include "common/base/plist/plist.h"

namespace output {

// JSON as plutil writes it: "/" as "\/", no line break at the end. Without
// 'readable' there is no white space and dictionaries keep their order; with
// it, two spaces per level, " : " after a key and the keys in the order of
// lessKey(). False if JSON cannot hold the value: a root that is not a
// dictionary or array, data, dates, UIDs, infinity and NaN.
bool writeJSON(const plist::Value &value, bool readable, std::string &text);

} // namespace output

#endif // OSXCROSS_PLUTIL_OUTPUT_JSON_H
