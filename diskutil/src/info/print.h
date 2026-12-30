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

#ifndef OSXCROSS_DISKUTIL_INFO_PRINT_H
#define OSXCROSS_DISKUTIL_INFO_PRINT_H

#include <ostream>

#include "common/base/plist/plist.h"

namespace info {

// The facts of collect() in the text layout of Apple's diskutil.
void printText(const plist::Value &facts, std::ostream &out);

} // namespace info

#endif // OSXCROSS_DISKUTIL_INFO_PRINT_H
