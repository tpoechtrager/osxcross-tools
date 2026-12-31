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

// The names in an image can hold anything, so both forms replace what is not
// safe in them, where Apple's tool writes it as it is.

// Replaces what XML cannot hold in the facts by U+FFFD. In place, as the runs
// of a large image take much memory.
void cleanForXML(plist::Value &facts);

// The facts of collect() in the text layout of Apple's diskutil, with control
// characters as \xNN.
void printText(const plist::Value &facts, std::ostream &out);

} // namespace info

#endif // OSXCROSS_DISKUTIL_INFO_PRINT_H
