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
 *  exception for OpenSSL; see diskutil/COPYING.                       *
 ***********************************************************************/

#ifndef OSXCROSS_DISKUTIL_INFO_COLLECT_H
#define OSXCROSS_DISKUTIL_INFO_COLLECT_H

// The facts of a disk image, as a dictionary with the keys of Apple's
// property list. Its members are in the order of the text output.

#include <string>

#include "common/base/plist/plist.h"

namespace info {

// Of a UDIF image or a raw disk; 'runs' adds the entries of the block tables.
// What cannot be told is left out.
bool collect(const std::string &path, bool runs, plist::Value &facts,
             std::string &error);

} // namespace info

#endif // OSXCROSS_DISKUTIL_INFO_COLLECT_H
