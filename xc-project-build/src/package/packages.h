/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/

#ifndef OSXCROSS_XC_PROJECT_BUILD_PACKAGE_PACKAGES_H
#define OSXCROSS_XC_PROJECT_BUILD_PACKAGE_PACKAGES_H

// The Swift packages of a project or workspace: SwiftPM resolves and fetches
// them into SourcePackages, honoring Package.resolved, and translate() makes
// targets of them.

#include <ostream>
#include <string>
#include <vector>

#include "project/container.h"

namespace package {

struct LoadOptions {
  std::string sourcePackagesDir; // absolute
  std::string swiftExec;         // SWIFT_EXEC of the command line
  // -disableAutomaticPackageResolution: only what Package.resolved has.
  bool onlyResolvedVersions = false;
  bool skipUpdates = false; // -skipPackageUpdates
  // Package.swift runs in a sandbox. Where there is none, load() fails.
  bool sandbox = true;
  // Makes no targets, for -resolvePackageDependencies.
  bool resolveOnly = false;
};

// True if a project refers to a package.
bool hasPackages(const project::Container &container);

// Resolves the packages of the container, writes what Xcode writes to
// Package.resolved and adds their targets. out gets the list of packages.
// Without a Swift toolchain, the container stays as it is, with a warning.
// False with a message.
bool load(project::Container &container, const LoadOptions &options,
          std::ostream &out, std::vector<std::string> &warnings,
          std::string &error);

} // namespace package

#endif // OSXCROSS_XC_PROJECT_BUILD_PACKAGE_PACKAGES_H
