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

#ifndef OSXCROSS_COMMON_CODESIGN_BUNDLE_BUNDLE_H
#define OSXCROSS_COMMON_CODESIGN_BUNDLE_BUNDLE_H

// The layout of bundles ("Bundle Programming Guide" and TN2206):
//
//   Foo.app/Contents/Info.plist, MacOS/Foo, Resources/  macOS app
//   Foo.app/Info.plist, Foo                             iOS-style ("shallow")
//   Foo.framework/Versions/A/Foo, Resources/Info.plist  macOS framework
//   Foo.framework/Foo, Info.plist                       shallow framework
//
// The signature of the main executable seals Info.plist (special slot 1)
// and _CodeSignature/CodeResources (slot 3), which lists the hashes of the
// other files of the bundle.

#include <string>

#include "common/base/plist/plist.h"
#include "common/base/util/bytes.h"

namespace bundle {

struct Bundle {
  std::string root;          // the path that was given
  std::string contentDir;    // what CodeResources is relative to
  std::string infoPlistPath;
  // Empty for a bundle without code, also if CFBundleExecutable names a
  // file that does not exist.
  std::string executablePath;
  util::Bytes infoPlistData;
  plist::Value infoPlist;
  bool shallow;              // no Contents/ directory
  bool versioned;            // Versions/<version>/, as in frameworks
  // The resource directory in the content directory, as the default rules
  // of Apple's codesign name it (BundleDiskRep::resourcesRelativePath()):
  // "Resources/", empty for a shallow bundle without a Resources/
  // directory, and "./" for a versioned bundle with its Info.plist in the
  // version directory, as the frameworks of the iOS simulator runtimes of
  // Xcode 12.5.1 have it.
  std::string resources;
  // The code has the signature of detached.h: the Info.plist of a bundle
  // without a main executable, or a main executable that is not Mach-O,
  // such as the static archive of a static framework.
  bool detached;
  util::Bytes detachedCode;

  Bundle() : shallow(false), versioned(false), detached(false) {}

  std::string getIdentifier() const;
  // What an identifier is derived from without CFBundleIdentifier: the name
  // of the bundle's directory. A versioned bundle keeps the name of its
  // executable, which frameworks name like themselves; Apple's codesign on
  // macOS 26 gives "." for such a framework.
  std::string getName() const;
  std::string getCodeResourcesPath() const;
};

// Reads the layout of the bundle at 'path', whatever its extension.
// 'version' selects the version of a versioned bundle (default:
// Versions/Current). Fails with the
// message of Apple's codesign if the directory is not a bundle.
bool openBundle(const std::string &path, const std::string &version,
                Bundle &bundle, std::string &error);

} // namespace bundle

#endif // OSXCROSS_COMMON_CODESIGN_BUNDLE_BUNDLE_H
