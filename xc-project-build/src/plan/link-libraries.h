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



#ifndef OSXCROSS_XC_PROJECT_BUILD_PLAN_LINK_LIBRARIES_H
#define OSXCROSS_XC_PROJECT_BUILD_PLAN_LINK_LIBRARIES_H

// The libraries that a link or libtool command takes, as the linker selects
// them, and whether they bring Swift objects with them.

#include <map>
#include <set>
#include <string>
#include <vector>

#include "plan/plan.h"
#include "settings/table.h"

namespace plan {

// The libraries that the command names with -l and -framework, in its search
// paths, or by their paths, also through -Wl and -Xlinker. -l finds static
// libraries only for libtool (staticOnly). Relative paths are below
// directory. known has the files that need not exist yet.
std::vector<std::string>
getLinkLibraries(const std::vector<std::string> &command,
                 const std::string &directory, bool staticOnly,
                 const std::set<std::string> &known);

// Whether a command takes a static library with Swift objects for arch.
// products are the libraries of the build (BuildContext::products). copies
// maps what the build copies to the file that it is copied from. Other files
// below the directories of the build and of the SDK are not read.
bool linksSwiftLibrary(const settings::Table &table, const std::string &arch,
                       bool staticOnly,
                       const std::vector<std::string> &command,
                       const BuildContext::Products &products,
                       const std::map<std::string, std::string> &copies);

} // namespace plan

#endif // OSXCROSS_XC_PROJECT_BUILD_PLAN_LINK_LIBRARIES_H
