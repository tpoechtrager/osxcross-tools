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
 *  exception for OpenSSL; see pkgutil/COPYING.                        *
 ***********************************************************************/

#ifndef PKGUTIL_FILES_BOM_H
#define PKGUTIL_FILES_BOM_H

#include <ostream>
#include <string>

namespace files {

// "pkgutil --bom <package>": writes the Bom members of the package (at the
// top level, and in each <name>.pkg directory of a product archive) into a
// new directory /tmp/<name of the package>.boms.<6 random characters> with
// the directory structure of the package (mode 0700 for the directories,
// 0644 for the files), and prints the path of each file. "Could not open
// package to extract Bom: <path>" on 'err' and status 1 for a path that
// cannot be read as a package or a member that cannot be written.
int extractBoms(const std::string &path, std::ostream &out,
                std::ostream &err);

} // namespace files

#endif // PKGUTIL_FILES_BOM_H
