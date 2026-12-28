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

#ifndef OSXCROSS_COMMON_FORMATS_PACKAGE_DIRECT_COMPONENT_H
#define OSXCROSS_COMMON_FORMATS_PACKAGE_DIRECT_COMPONENT_H

// What productbuild packs itself: the component package of one bundle
// (--component) or of a folder (--root, --content), and what the
// Distribution says of a bundle. The bundle rules are not those of pkgbuild:
// no bundle is relocatable, and nothing is left out by a filter.

#include <string>
#include <vector>

#include "common/formats/package/component-package.h"
#include "common/formats/package/tree.h"

namespace package {

struct DirectComponent {
  DirectComponent() {}

  Tree tree;
  // Of ComponentPackage::prepare(); 'payload' points to 'tree'. The
  // generator, the payload settings and the compression are the caller's.
  ComponentSettings settings;

  // Of a single bundle.
  PlistString shortVersion;
  std::string title;
  std::string minimumSystemVersion;
  std::vector<std::string> architectures; // of the main executable

private:
  DirectComponent(const DirectComponent &);
  DirectComponent &operator=(const DirectComponent &);
};

enum DirectResult {
  DIRECT_OK,
  DIRECT_NOT_A_BUNDLE, // the folder names no identifier; 'error' is empty
  DIRECT_FAILED        // 'error' has the reason
};

// Reads the bundle at 'path', which is installed into the folder that holds
// it.
// 'secrets' as TreeRules has them.
DirectResult readDirectComponent(const std::string &path,
                                 DirectComponent &component,
                                 std::string &error,
                                 const FileList &secrets = FileList());

// Reads the folder 'path'. Its name is the identifier, and it is installed
// without an install location.
bool readDirectRoot(const std::string &path, DirectComponent &component,
                    std::string &error, const FileList &secrets = FileList());

// Reads the folder 'path' as in-app content: its name is the identifier, and
// it has no bundle records.
bool readDirectContent(const std::string &path, DirectComponent &component,
                       std::string &error,
                       const FileList &secrets = FileList());

} // namespace package

#endif // OSXCROSS_COMMON_FORMATS_PACKAGE_DIRECT_COMPONENT_H
