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

#ifndef OSXCROSS_COMMON_FORMATS_PACKAGE_PACKAGE_SEARCH_H
#define OSXCROSS_COMMON_FORMATS_PACKAGE_PACKAGE_SEARCH_H

// Finds the package that a URL of a Distribution names. Only the file name of
// the URL counts, as with Apple's productbuild: nothing is loaded from the
// network or from another folder.

#include <string>
#include <vector>

namespace package {

// Looks for the file in 'directories' in their order and then in the current
// one. A link that leads out of its folder is refused, and so are absolute
// paths and file: URLs with one.
bool findPackage(const std::string &url,
                 const std::vector<std::string> &directories,
                 std::string &path, std::string &error);

// True if 'path', with links resolved, is below the folder 'directory'.
bool isBelow(const std::string &path, const std::string &directory);

} // namespace package

#endif // OSXCROSS_COMMON_FORMATS_PACKAGE_PACKAGE_SEARCH_H
