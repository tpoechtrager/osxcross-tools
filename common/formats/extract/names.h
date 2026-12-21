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

#ifndef OSXCROSS_COMMON_FORMATS_EXTRACT_NAMES_H
#define OSXCROSS_COMMON_FORMATS_EXTRACT_NAMES_H

// The names of archive entries, as the extraction takes them. One function
// checks the names in an archive and the paths that the user selects.

#include <string>
#include <vector>

namespace unpack {

// The longest name of one directory entry that is accepted (NAME_MAX of the
// systems that the tool runs on).
const size_t MaxComponentSize = 255;

// Checks a name and gives its components. Accepted are relative paths whose
// components are not empty, ".", ".." or longer than MaxComponentSize, and
// have no NUL. A leading "./" (repeated, with slashes behind it) and one
// trailing '/' are dropped. "." and "./" are the root: the result has no
// components, which is not an error. Fails, with a reason that starts with a
// lower case letter, for an absolute path and for the other violations.
// Backslashes and colons are ordinary characters.
bool splitName(const std::string &name, std::vector<std::string> &components,
               std::string &error);

// The components joined with '/', for a message or as a key.
std::string joinName(const std::vector<std::string> &components,
                     size_t count);

// Whether 'path' is the same as 'selection' or below it, both as joinName()
// gives them. "a" selects "a" and "a/b", not "ab". An empty selection (the
// root) selects everything.
bool isSelectedBy(const std::string &selection, const std::string &path);

} // namespace unpack

#endif // OSXCROSS_COMMON_FORMATS_EXTRACT_NAMES_H
