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

#ifndef OSXCROSS_PLISTBUDDY_COMMAND_VALUE_H
#define OSXCROSS_PLISTBUDDY_COMMAND_VALUE_H

// The values of Add, Set, Clear and Import.

#include <string>

#include "common/base/plist/plist.h"

namespace command {

// The type of a name like "integer", in any case; NONE for other names.
plist::Value::Type findType(const std::string &name);

// The value of 'type' that 'text' stands for; dictionaries and arrays are
// empty. False with the message.
bool makeValue(plist::Value::Type type, const std::string &text,
               plist::Value &value, std::string &error);

} // namespace command

#endif // OSXCROSS_PLISTBUDDY_COMMAND_VALUE_H
