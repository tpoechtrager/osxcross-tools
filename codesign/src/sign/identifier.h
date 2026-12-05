/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#ifndef OSXCROSS_CODESIGN_SIGN_IDENTIFIER_H
#define OSXCROSS_CODESIGN_SIGN_IDENTIFIER_H

// The identifier that codesign gives code when none is given with -i.

#include <string>

#include "util/bytes.h"

namespace sign {

// The file name without its last extension, unless the extension starts
// with a digit and the character before the dot is not a digit: "tool.1"
// stays, "libfoo.dylib" becomes "libfoo", "tool-1.2" becomes "tool-1".
// Apple's codesign behaves like this; the rule was found by signing 24
// names with it on macOS 26.
std::string getCanonicalName(const std::string &fileName);

// The identifier of a Mach-O file that is not in a bundle: the
// CFBundleIdentifier of its embedded Info.plist, otherwise the canonical
// name, with 'prefix' in front if it has no dot. If it still has no dot, a
// dash and the hexadecimal digits of "UUID" and of the LC_UUID of the first
// architecture follow, so that the identifier is unique. 'infoPlist' and
// 'uuid' may be empty.
std::string deriveIdentifier(const std::string &fileName,
                             const std::string &prefix,
                             const util::Bytes &infoPlist,
                             const util::Bytes &uuid);

} // namespace sign

#endif // OSXCROSS_CODESIGN_SIGN_IDENTIFIER_H
