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
 *  exception for OpenSSL; see pkgbuild/COPYING.                       *
 ***********************************************************************/

#ifndef PKGBUILD_PROGRAM_PAYLOAD_SOURCE_H
#define PKGBUILD_PROGRAM_PAYLOAD_SOURCE_H

// What --root or --component names for the payload of a package: the folder
// and its bundles.

#include <ostream>
#include <string>

#include "common/formats/package/bundles.h"
#include "common/formats/package/package-info.h"
#include "common/formats/package/tree.h"
#include "program/options.h"

namespace program {

struct PayloadSource {
  PayloadSource() : hasSingleComponent(false) {}

  package::Tree tree;
  // Of --component: where the components are installed, and the bundle of a
  // single one, which gives the identifier and version.
  std::string installLocation;
  bool hasSingleComponent;
  package::Bundle component;
};

// Collects the folder of --root and sets the bundle lists of 'info'.
bool readRoot(const Options &options, const package::TreeRules &rules,
              PayloadSource &source, package::PackageInfo &info,
              std::ostream &out, std::ostream &err, std::string &error);

// The same for --component.
bool readComponents(const Options &options, const package::TreeRules &rules,
                    PayloadSource &source, package::PackageInfo &info,
                    std::ostream &out, std::ostream &err, std::string &error);

// --analyze: writes the component property list of the folder of --root.
bool analyzeRoot(const Options &options, const package::TreeRules &rules,
                 std::ostream &out, std::ostream &err, std::string &error);

} // namespace program

#endif // PKGBUILD_PROGRAM_PAYLOAD_SOURCE_H
