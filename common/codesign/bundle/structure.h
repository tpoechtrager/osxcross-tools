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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_COMMON_CODESIGN_BUNDLE_STRUCTURE_H
#define OSXCROSS_COMMON_CODESIGN_BUNDLE_STRUCTURE_H

// The parts of a bundle that CodeResources does not seal: what is next to
// Contents/ or Versions/, and the files of the signature. The rules are those
// of BundleDiskRep in Apple's libsecurity_codesigning, measured with codesign
// on macOS 26. Each function returns false after an error; otherwise 'status'
// is VALID or tells what is wrong (verify::getMessage()).

#include <string>

#include "common/codesign/bundle/bundle.h"
#include "common/codesign/verify/signature.h"

namespace bundle {

// Checks the root directory of an app or of a versioned framework. An app
// may have .DS_Store and a few other files of the Finder next to Contents/
// (UNSEALED_ROOT). A framework may only have Versions/, with a link Current,
// links into Versions/Current/ and a module.map (UNSEALED_FRAMEWORK_ROOT).
// A shallow bundle has no such place.
bool checkRoot(const Bundle &bundle, verify::Status &status,
               std::string &error);

// Checks that _CodeSignature/ has nothing but the files of the signature
// (UNSEALED_ROOT).
bool checkSignatureDirectory(const Bundle &bundle, verify::Status &status,
                             std::string &error);

// Whether _CodeSignature/ has only regular files. Apple's codesign does not
// remove a signature if it has a directory or a link.
bool checkSignatureFiles(const Bundle &bundle, verify::Status &status,
                         std::string &error);

// Checks everything that Apple's codesign checks unless --no-strict, when it
// signs and when it verifies: both of
// the above, that the executable and the Info.plist are regular files
// (NOT_REGULAR_FILE), and that a framework shows its own ones in its root
// directory (AMBIGUOUS_BUNDLE). With 'quick', as for nested code without
// --deep, _CodeSignature/ is left out.
bool checkStructure(const Bundle &bundle, bool quick, verify::Status &status,
                    std::string &error);

// Whether Contents/ or the current version is a directory of the bundle, and
// not a link to one outside of it, which may belong to another bundle or
// contain this one.
bool hasOwnContents(const Bundle &bundle);

} // namespace bundle

#endif // OSXCROSS_COMMON_CODESIGN_BUNDLE_STRUCTURE_H
