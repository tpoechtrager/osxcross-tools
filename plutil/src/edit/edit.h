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

#ifndef OSXCROSS_PLUTIL_EDIT_EDIT_H
#define OSXCROSS_PLUTIL_EDIT_EDIT_H

#include <string>

#include "common/base/plist/plist.h"

namespace edit {

// Whether 'type' is one of -insert and -replace.
bool isValueType(const std::string &type);

// The value of -insert and -replace, 'type' being "-bool" and so on. False
// with the message.
bool makeValue(const std::string &type, const std::string &text,
               plist::Value &value, std::string &error);

// -insert, or -replace with 'replace'. False with the message.
bool insert(plist::Value &root, const std::string &path,
            const plist::Value &value, bool replace, bool append,
            std::string &error);

// -remove. False with the message.
bool remove(plist::Value &root, const std::string &path, std::string &error);

} // namespace edit

#endif // OSXCROSS_PLUTIL_EDIT_EDIT_H
