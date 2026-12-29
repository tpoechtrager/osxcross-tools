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

#ifndef OSXCROSS_PLUTIL_OUTPUT_SOURCE_H
#define OSXCROSS_PLUTIL_OUTPUT_SOURCE_H

// The Swift and Objective-C literals of -convert, as plutil writes them
// (measured with plutil of macOS 27). Where Apple's literals do not compile
// or change a number, they are escaped or written in full.

#include <string>

#include "common/base/plist/plist.h"

namespace output {

struct Source {
  std::string code;
  std::string header; // the declaration of Objective-C
};

// The literals for 'value' read from the file 'input', "-" being the standard
// input. False with the message.
bool writeSwift(const plist::Value &value, const std::string &input,
                Source &source, std::string &error);
bool writeObjC(const plist::Value &value, const std::string &input,
               Source &source, std::string &error);

} // namespace output

#endif // OSXCROSS_PLUTIL_OUTPUT_SOURCE_H
