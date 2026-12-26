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

#ifndef OSXCROSS_XC_PROJECT_BUILD_PLAN_RESOURCES_H
#define OSXCROSS_XC_PROJECT_BUILD_PLAN_RESOURCES_H

// The resources that xc-project-build converts itself instead of copying
// them: string catalogs. The reader is in common/formats/resources/.

#include <string>
#include <vector>

#include "common/formats/resources/string-catalog.h"
#include "settings/table.h"

namespace plan {

// Reads and compiles a string catalog. The error starts with its path.
bool readStringCatalog(const std::string &path,
                       std::vector<resources::LanguageTables> &tables,
                       std::vector<std::string> &warnings, std::string &error);

// The files that the tables of a catalog become, below dir: for each
// language <language>.lproj/<name of the catalog>.strings and .stringsdict.
std::vector<std::string>
getStringCatalogFiles(const std::string &catalog, const std::string &dir,
                      const std::vector<resources::LanguageTables> &tables);

} // namespace plan

#endif // OSXCROSS_XC_PROJECT_BUILD_PLAN_RESOURCES_H
