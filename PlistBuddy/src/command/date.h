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

#ifndef OSXCROSS_PLISTBUDDY_COMMAND_DATE_H
#define OSXCROSS_PLISTBUDDY_COMMAND_DATE_H

// The dates of PlistBuddy, "Thu Feb 29 12:34:56 UTC 2024". Without "UTC" or
// "GMT" they are in local time.

#include <string>

#include "common/base/plist/plist.h"

namespace command {

// The DATE value of 'text'; false for text that is no date. Also
// "02/29/24", of which Apple's tool reads the first two digits of the year.
bool parseDate(const std::string &text, plist::Value &date);

// A DATE value in local time.
std::string formatDate(const plist::Value &date);

} // namespace command

#endif // OSXCROSS_PLISTBUDDY_COMMAND_DATE_H
