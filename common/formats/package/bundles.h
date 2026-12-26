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

#ifndef OSXCROSS_COMMON_FORMATS_PACKAGE_BUNDLES_H
#define OSXCROSS_COMMON_FORMATS_PACKAGE_BUNDLES_H

// The bundles among the entries of a package, as pkgbuild finds them: a
// folder with an Info.plist in Contents/, in Resources/ or at its top that
// names an identifier. The extension of the folder does not matter.

#include <cstddef>
#include <string>
#include <vector>

#include "common/formats/package/package-info.h"
#include "common/formats/package/tree.h"

namespace package {

struct Bundle {
  Bundle() : entry(0), executable(0) {}

  size_t entry;     // the folder in the tree
  std::string path; // its path in the tree, empty for the root
  std::string id;   // CFBundleIdentifier, which may be empty
  PlistString shortVersion;
  PlistString version;
  // What a product that is made from the bundle says.
  std::string title; // CFBundleDisplayName, else CFBundleName
  std::string minimumSystemVersion; // LSMinimumSystemVersion
  size_t executable; // the entry of the main executable; 0: none
};

// The bundles below the root of 'tree', sorted by their paths. The folders
// between a bundle and its Info.plist, such as Contents, are not bundles.
// Links are followed within the tree only. Fails if an Info.plist cannot be
// read.
bool findBundles(const Tree &tree, std::vector<Bundle> &bundles,
                 std::string &error);

// The version of a package that takes it from 'bundle': three numbers from
// CFBundleShortVersionString, "0" without one.
std::string packageVersion(const Bundle &bundle);

} // namespace package

#endif // OSXCROSS_COMMON_FORMATS_PACKAGE_BUNDLES_H
