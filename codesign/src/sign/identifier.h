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

#include "common/base/plist/plist.h"
#include "common/base/util/bytes.h"

namespace sign {

// Reads the Info.plist of a __TEXT,__info_plist section. As Apple's
// codesign on macOS 26, it ignores what follows the first "</plist>":
// codesign_allocate of Xcode 27.3 has two copies of its Info.plist there.
bool parseInfoPlistSection(const util::Bytes &section, plist::Value &value);

// The file name as Apple's codesign (DiskRep::canonicalIdentifier) turns
// it into an identifier: without its last extension unless that starts
// with a digit or is empty, and of a version at the end only the first
// number: "libfoo.dylib" becomes "libfoo", "tool-1.2" "tool-1",
// "macos10.11.4" "macos10", "tool.1.2" "tool.1"; "tool.1" and "x." stay.
std::string getCanonicalName(const std::string &fileName);

// The identifier of a file that is not in a bundle: the
// CFBundleIdentifier of its embedded Info.plist, otherwise the canonical
// name, with 'prefix' in front if it has no dot. If it still has no dot, a
// dash and the hexadecimal digits of 'identification' follow, so that the
// identifier is unique. That is what Apple's codesign calls the
// identification of the code (DiskRep::identification()): "UUID" and the
// LC_UUID of the first architecture of a Mach-O file, the SHA-1 of the
// trailer of a disk image. 'infoPlist' and 'identification' may be empty;
// signatures with a certificate leave 'identification' empty.
std::string deriveIdentifier(const std::string &fileName,
                             const std::string &prefix,
                             const util::Bytes &infoPlist,
                             const util::Bytes &identification);

// The identifier of the main code of a bundle. Without the key
// CFBundleIdentifier in 'infoPlist' (the Info.plist of the bundle), a
// nonempty CFBundleName is taken as it is, only with 'prefix' in front if it
// has no dot, and without 'identification'. Without both, deriveIdentifier()
// with 'bundleName', which is not the name of the executable.
std::string deriveBundleIdentifier(const std::string &bundleName,
                                   const std::string &prefix,
                                   const util::Bytes &infoPlist,
                                   const util::Bytes &identification);

} // namespace sign

#endif // OSXCROSS_CODESIGN_SIGN_IDENTIFIER_H
