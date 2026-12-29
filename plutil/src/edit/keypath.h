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
 *  exception for OpenSSL; see plutil/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_PLUTIL_EDIT_KEYPATH_H
#define OSXCROSS_PLUTIL_EDIT_KEYPATH_H

#include <string>
#include <vector>

#include "common/base/plist/plist.h"

namespace edit {

// The parts of a key path, separated by dots; "\." is a dot within a key.
// Empty parts stay: "a." names the key "" of "a".
std::vector<std::string> splitKeyPath(const std::string &path);

// An index of an array: decimal with an optional sign. Numbers out of the
// range of long long stop at its limits.
bool parseIndex(const std::string &text, long long &index);

// The value at 'path', or null.
const plist::Value *find(const plist::Value &root, const std::string &path);

// The member 'part' of a dictionary or array, or null.
plist::Value *getMember(plist::Value &container, const std::string &part);

} // namespace edit

#endif // OSXCROSS_PLUTIL_EDIT_KEYPATH_H
