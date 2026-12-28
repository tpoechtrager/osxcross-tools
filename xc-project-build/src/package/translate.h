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

#ifndef OSXCROSS_XC_PROJECT_BUILD_PACKAGE_TRANSLATE_H
#define OSXCROSS_XC_PROJECT_BUILD_PACKAGE_TRANSLATE_H

// The targets of Swift packages as targets of projects in memory, one project
// for each package, and what the targets that use their products get: order,
// search paths, link options, resources and binary targets. Only the targets
// that a product in use reaches are made.

#include <map>
#include <set>
#include <string>
#include <vector>

#include "package/manifest.h"
#include "project/container.h"

namespace package {

struct Package {
  std::string identity;
  std::string dir;
  std::string description; // "Name: location @ version" in the list
  bool versioned;          // from a source control requirement
  Manifest manifest;
};

// Makes the projects of the products that the targets of the container use,
// appends them to it and adds what the targets need. generatedDir gets the
// module maps and accessors. False with a message.
bool translate(project::Container &container,
               const std::vector<Package> &packages,
               const std::string &generatedDir,
               std::vector<std::string> &warnings, std::string &error);

} // namespace package

#endif // OSXCROSS_XC_PROJECT_BUILD_PACKAGE_TRANSLATE_H
