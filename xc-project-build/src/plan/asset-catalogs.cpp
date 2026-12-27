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

#include "plan/asset-catalogs.h"

#include <algorithm>
#include <cerrno>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "plan/interface-builder.h"
#include "plan/paths.h"

namespace plan {
namespace {

const char *const StrictSetting =
    "OSXCROSS_TOOLS_XC_PROJECT_BUILD_STRICT_ASSET_CATALOGS";

bool isStrict(const settings::Table &table) {
  if (!table.get(StrictSetting).empty())
    return table.isYes(StrictSetting);

  std::string value;
  return platform::getEnvironment(StrictSetting, value) && value == "YES";
}

// Every file of a catalog: a file that is added to it is an input, too.
bool listInputs(const std::string &dir, std::vector<std::string> &files,
                std::string &error) {
  std::vector<platform::DirectoryEntry> entries;

  if (!platform::listDirectory(dir, entries)) {
    error = "unable to read '" + dir + "': " +
            platform::getErrorMessage(errno);
    return false;
  }

  std::sort(entries.begin(), entries.end(),
            [](const platform::DirectoryEntry &a,
               const platform::DirectoryEntry &b) { return a.name < b.name; });

  for (const platform::DirectoryEntry &entry : entries) {
    const std::string path = util::joinPath(dir, entry.name);

    if (entry.type != platform::FILE_DIRECTORY)
      files.push_back(path);
    else if (!listInputs(path, files, error))
      return false;
  }

  return true;
}

} // unnamed namespace

bool hasAssetCompiler(const settings::Table &table) {
  return hasInterfaceCompiler(table);
}

Step planAssetCatalogs(const std::vector<std::string> &catalogs,
                       const settings::Table &table,
                       const ExternalProgram &program,
                       const std::string &resources,
                       const std::string &appIcon,
                       const std::string &partialPlist) {
  const bool catalyst = table.isYes("IS_MACCATALYST");
  const std::string platformName = table.get("PLATFORM_NAME");
  const std::string scratch =
      util::joinPath(table.get("TARGET_TEMP_DIR"), "external/assets");
  Step step;
  step.kind = "CompileAssetCatalog";
  step.title = getTitlePath(resources);

  for (const std::string &catalog : catalogs)
    step.title += " " + getTitlePath(catalog);

  step.dir = table.get("SRCROOT");
  step.toolIdentity = program.identity;
  step.external.scratch = scratch;
  step.external.stagedRoot = scratch + "/out";
  step.external.publishRoot = resources;
  step.external.manifest = scratch + ".published";
  step.external.leftOut = scratch + ".left-out";
  step.external.searchPath = program.searchPath;

  step.command = program.command;
  step.command.insert(step.command.end(), catalogs.begin(), catalogs.end());
  step.command.insert(
      step.command.end(),
      {"--compile", step.external.stagedRoot, "--output-partial-info-plist",
       partialPlist, "--platform", catalyst ? "macosx" : platformName});

  if (catalyst)
    step.command.insert(step.command.end(), {"--ui-framework-family", "uikit"});

  for (const std::string &device : getTargetDevices(table))
    step.command.insert(step.command.end(), {"--target-device", device});

  step.command.insert(
      step.command.end(),
      {"--minimum-deployment-target",
       table.get(platformName == "macosx" && !catalyst
                     ? "MACOSX_DEPLOYMENT_TARGET"
                     : "IPHONEOS_DEPLOYMENT_TARGET")});

  if (!appIcon.empty())
    step.command.insert(step.command.end(), {"--app-icon", appIcon});

  const std::string accent =
      table.get("ASSETCATALOG_COMPILER_GLOBAL_ACCENT_COLOR_NAME");

  if (!accent.empty())
    step.command.insert(step.command.end(), {"--accent-color", accent});

  step.command.insert(step.command.end(), {"--warnings", "--notices",
                                           "--output-format",
                                           "human-readable-text"});

  if (program.isOurs && !isStrict(table))
    step.command.push_back("--skip-unsupported");

  for (const std::string &catalog : catalogs) {
    if (step.error.empty())
      listInputs(catalog, step.inputs, step.error);
  }

  step.external.products = {
      {step.external.stagedRoot, resources, ExternalProduct::TREE},
      {partialPlist, std::string(), ExternalProduct::PLIST}};
  step.outputs = {partialPlist};
  return step;
}

} // namespace plan
