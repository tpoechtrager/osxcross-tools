/***********************************************************************
 *  OSXCross xcodebuild                                                *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xcodebuild/COPYING.                     *
 ***********************************************************************/


#ifndef OSXCROSS_XCODEBUILD_JSON_JSON_H
#define OSXCROSS_XCODEBUILD_JSON_JSON_H

// JSON output in the layout of Apple's xcodebuild (-list -json,
// -showBuildSettings -json):
//
//   {
//     "project" : {
//       "configurations" : [
//         "Debug",
//         "Release"
//       ],
//       "name" : "tool"
//     }
//   }
//
// Two spaces per level, " : " between a key and its value, keys sorted by
// compareKeys(), "/" not escaped, and a line break at the end.

#include <string>

#include "plist/plist.h"

namespace json {

// The order of the keys in Apple's output: character by character, '_'
// before the other punctuation, that before digits, and digits before
// letters, which compare without regard to case. Keys that are equal in
// this order are sorted by their bytes.
bool compareKeys(const std::string &a, const std::string &b);

// Writes dictionaries, arrays, strings, booleans and numbers (INTEGER and
// REAL as their text). Other values are written as null. Strings must be
// UTF-8; control characters are written as escapes.
std::string write(const plist::Value &value);

} // namespace json

#endif // OSXCROSS_XCODEBUILD_JSON_JSON_H
