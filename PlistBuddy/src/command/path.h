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
 *  exception for OpenSSL; see PlistBuddy/COPYING.                     *
 ***********************************************************************/

#ifndef OSXCROSS_PLISTBUDDY_COMMAND_PATH_H
#define OSXCROSS_PLISTBUDDY_COMMAND_PATH_H

// The entry paths of PlistBuddy, ":dict:array:0".

#include <string>
#include <vector>

#include "command/parser.h"
#include "common/base/plist/plist.h"

namespace command {

struct Path {
  std::string text; // as in messages
  // The names, without the empty ones.
  std::vector<std::string> keys;
  // A colon at the end names a new element of an array, or the key "".
  bool trailing;
};

Path makePath(const Word &word);

// The entry that 'keys' name, or null.
plist::Value *find(plist::Value &root, const std::vector<std::string> &keys);

enum Inserted { ADDED, EXISTS, CANNOT };

// Adds 'value' at 'path', creating missing dictionaries.
Inserted insert(plist::Value &root, const Path &path,
                const plist::Value &value);

// Removes the entry at 'path', which find() has found.
void erase(plist::Value &root, const Path &path);

} // namespace command

#endif // OSXCROSS_PLISTBUDDY_COMMAND_PATH_H
