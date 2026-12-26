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

#ifndef OSXCROSS_COMMON_FORMATS_PACKAGE_COMPONENT_PROPERTIES_H
#define OSXCROSS_COMMON_FORMATS_PACKAGE_COMPONENT_PROPERTIES_H

// The component property list of pkgbuild: what the installer does with each
// bundle of a package, and the <bundle> lists of the PackageInfo that follow
// from it.

#include <string>
#include <vector>

#include "common/formats/package/bundles.h"
#include "common/formats/package/package-info.h"

namespace package {

// One dictionary of the list. A key that is missing means off.
struct ComponentProperties {
  ComponentProperties()
      : relocatable(false), versionChecked(false), strictIdentifier(false) {}

  std::string path; // RootRelativeBundlePath without "." and ".."
  bool relocatable;
  bool versionChecked;
  bool strictIdentifier;
  std::string overwriteAction;   // "upgrade", "update" or anything else
  std::string preInstallScript;  // a path in the scripts folder, or empty
  std::string postInstallScript;
  std::string scriptTimeout;     // empty: the default
  std::vector<std::string> previousNames;
  std::vector<ComponentProperties> children; // ChildBundles
};

// Reads an XML or binary property list.
bool readComponentProperties(const std::string &data,
                             std::vector<ComponentProperties> &list,
                             std::string &error);

// The XML property list, as pkgbuild --analyze writes it. It holds only what
// defaultComponentProperties() sets.
std::string
writeComponentProperties(const std::vector<ComponentProperties> &list);

// What pkgbuild takes for the bundles of a folder without a list, and what
// --analyze writes: the outermost bundles with their nested ones as children.
std::vector<ComponentProperties>
defaultComponentProperties(const std::vector<Bundle> &bundles);

// What pkgbuild --component sets for the bundles that are named, without a
// list: their elements in the order of their paths, also a repeated one. The
// bundles within them are not listed.
void addComponentBundles(std::vector<Bundle> named, PackageInfo &info);

// Sets the bundle elements and lists of 'info' for the bundles that 'list'
// names, sorted by path; other bundles are not listed. Of two dictionaries
// for one bundle the last counts. Fails for a path that is no bundle of
// 'bundles'.
bool applyComponentProperties(const std::vector<ComponentProperties> &list,
                              const Tree &tree,
                              const std::vector<Bundle> &bundles,
                              PackageInfo &info, std::string &error);

} // namespace package

#endif // OSXCROSS_COMMON_FORMATS_PACKAGE_COMPONENT_PROPERTIES_H
