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


#ifndef OSXCROSS_XC_PROJECT_BUILD_PLAN_SWIFT_MODULE_MAP_H
#define OSXCROSS_XC_PROJECT_BUILD_PLAN_SWIFT_MODULE_MAP_H

// The module map of a framework with Swift sources, as Xcode 27.3 writes it.
//
// The Swift header of the framework is the submodule <module>.Swift. While
// the Swift sources are compiled, they import the module of their own
// Objective-C headers (-import-underlying-module), and the header does not
// exist yet or is that of the last build. swiftc therefore gets a second map
// without it, in the place of the first one, through an overlay:
//
//   module.modulemap              the map for the framework
//   unextended-module.modulemap   the map for its own Swift sources
//   unextended-module-overlay.yaml

#include <map>
#include <set>
#include <string>
#include <vector>

#include "plan/plan.h"
#include "settings/table.h"

namespace plan {

// A framework without other headers in its map.
std::string formatSwiftOnlyModuleMap(const settings::Table &table);

struct SwiftModuleMap {
  std::vector<Step> steps;
  std::string overlay; // unextended-module-overlay.yaml
  std::string unextended;
  std::string mapped; // the file in the framework that the overlay replaces
};

// Writes both maps to TARGET_TEMP_DIR. The part for the Objective-C headers
// is the text of map, or the file source if that is not empty.
SwiftModuleMap planSwiftModuleMap(const settings::Table &table,
                                  const std::string &map,
                                  const std::string &source);

struct ModuleHeaders {
  std::set<std::string> files;
  // Headers of which this is not known, such as those of a submodule with
  // "requires" or those that <Name.h> names.
  std::set<std::string> maybe;
  // False if the module can have others, as a file cannot be read or the
  // module map has an umbrella directory or names another module map.
  bool complete = true;
};

// The headers that a module map (.modulemap) or an umbrella header names, and
// those that they include. framework is the name of the framework, and headers
// has its headers, from their names to their files; others are left out.
ModuleHeaders
findModuleHeaders(const std::string &file, const std::string &framework,
                  const std::map<std::string, std::string> &headers);

} // namespace plan

#endif // OSXCROSS_XC_PROJECT_BUILD_PLAN_SWIFT_MODULE_MAP_H
