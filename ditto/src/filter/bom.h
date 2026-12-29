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
 *  exception for OpenSSL; see ditto/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_DITTO_FILTER_BOM_H
#define OSXCROSS_DITTO_FILTER_BOM_H

// --bom: only what a bill of materials lists is copied.

#include <set>
#include <string>

namespace filter {

// The paths of the Bom at 'path' and those of the directories above them,
// relative and without "./". The whole Bom is read.
bool readBomPaths(const std::string &path, std::set<std::string> &paths,
                  std::string &error);

} // namespace filter

#endif // OSXCROSS_DITTO_FILTER_BOM_H
