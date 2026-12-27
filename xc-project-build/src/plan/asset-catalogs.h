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

#ifndef OSXCROSS_XC_PROJECT_BUILD_PLAN_ASSET_CATALOGS_H
#define OSXCROSS_XC_PROJECT_BUILD_PLAN_ASSET_CATALOGS_H

// The step that compiles the asset catalogs of a target with actool, the one
// of these tools or Apple's.

#include <string>
#include <vector>

#include "plan/external-tools.h"
#include "plan/plan.h"
#include "settings/table.h"

namespace plan {

// True for the platforms that actool is called for.
bool hasAssetCompiler(const settings::Table &table);

// The one call for all catalogs of a target. What actool writes goes into
// the resources folder, and its Info.plist keys into partialPlist. appIcon
// is empty for a target without one.
Step planAssetCatalogs(const std::vector<std::string> &catalogs,
                       const settings::Table &table,
                       const ExternalProgram &program,
                       const std::string &resources,
                       const std::string &appIcon,
                       const std::string &partialPlist);

// The generated symbols of a target, which its sources name.
struct AssetSymbols {
  bool generate = false;
  std::vector<std::string> catalogs;
  std::string swift; // empty without Swift sources
  std::string header;
  std::string index;
};

// Whether the settings ask for them.
bool wantsAssetSymbols(const settings::Table &table);

// The call of actool that writes them, before the sources are compiled.
Step planAssetSymbols(const AssetSymbols &symbols, const settings::Table &table,
                      const ExternalProgram &program);

} // namespace plan

#endif // OSXCROSS_XC_PROJECT_BUILD_PLAN_ASSET_CATALOGS_H
