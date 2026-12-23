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

#ifndef OSXCROSS_COMMON_BASE_PLIST_OPENSTEP_H
#define OSXCROSS_COMMON_BASE_PLIST_OPENSTEP_H

// OpenStep ("old-style ASCII") property lists, the format of
// project.pbxproj:
//
//   // !$*UTF8*$!
//   {
//     archiveVersion = 1;
//     objects = { 0123ABCD = { isa = PBXProject; }; };
//     list = ( a, "b c", <0fbd 77>, );
//   }
//
// Values are strings (quoted with " or ', or unquoted from the characters
// A-Z a-z 0-9 _ $ / : . -), data in angle brackets, arrays in parentheses
// with an optional comma after the last element, and dictionaries in
// braces, where every entry ends with a semicolon. Keys are strings, and
// "key;" is short for "key = key;".
// Comments are // to the end of the line and /* */.

#include <string>

#include "common/base/plist/plist.h"

namespace plist {

// Reads one value, normally a dictionary, followed by nothing but
// whitespace and comments. The text is UTF-8. Quoted strings know the
// escapes \a \b \f \n \r \t \v \" \' \\, a backslash before a line break,
// \U with up to four hexadecimal digits (UTF-16, surrogate pairs are
// joined), and up to three octal digits for a byte below 0x80.
// Strings and data become STRING and DATA values; nothing else has a type
// of its own. Values nested more than 64 levels deep are rejected.
//
// On an error, returns false, resets value to NONE and sets error to a
// message with the line number ("line 3: expected ';'").
bool parseOpenStep(const std::string &text, Value &value, std::string &error);

// Like parseOpenStep(), but also reads the text of a .strings file: the
// entries of a dictionary without braces around them, or none.
bool parseStrings(const std::string &text, Value &value, std::string &error);

} // namespace plist

#endif // OSXCROSS_COMMON_BASE_PLIST_OPENSTEP_H
