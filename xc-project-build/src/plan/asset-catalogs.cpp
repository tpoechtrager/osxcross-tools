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

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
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

std::string getBundleIdentifier(const settings::Table &table) {
  const std::string value =
      table.get("ASSETCATALOG_COMPILER_BUNDLE_IDENTIFIER");
  return value.empty() ? table.get("PRODUCT_BUNDLE_IDENTIFIER") : value;
}

// The options that both calls of actool have.
void addPlatform(std::vector<std::string> &command,
                 const settings::Table &table) {
  const bool catalyst = table.isYes("IS_MACCATALYST");
  const std::string platformName = table.get("PLATFORM_NAME");

  command.insert(command.end(),
                 {"--platform", catalyst ? "macosx" : platformName});

  if (catalyst)
    command.insert(command.end(), {"--ui-framework-family", "uikit"});

  for (const std::string &device : getTargetDevices(table))
    command.insert(command.end(), {"--target-device", device});

  command.insert(command.end(),
                 {"--minimum-deployment-target",
                  table.get(platformName == "macosx" && !catalyst
                                ? "MACOSX_DEPLOYMENT_TARGET"
                                : "IPHONEOS_DEPLOYMENT_TARGET")});
}

// The settings that only the compilation of the catalogs takes, with the
// options that Xcode passes for them.
void addCatalogSettings(std::vector<std::string> &command,
                        const settings::Table &table) {
  if (table.isYes("ASSETCATALOG_COMPILER_INCLUDE_ALL_APPICON_ASSETS"))
    command.push_back("--include-all-app-icons");

  for (const std::string &name :
       table.getList("ASSETCATALOG_COMPILER_ALTERNATE_APPICON_NAMES"))
    command.insert(command.end(), {"--alternate-app-icon", name});

  const std::string compress =
      table.get("ASSETCATALOG_COMPILER_COMPRESS_PNGS").empty()
          ? "COMPRESS_PNG_FILES"
          : "ASSETCATALOG_COMPILER_COMPRESS_PNGS";

  if (table.get(compress).empty()
          ? table.get("PLATFORM_NAME") != "macosx"
          : table.isYes(compress))
    command.push_back("--compress-pngs");

  const std::string localizations =
      "ASSETCATALOG_COMPILER_INCLUDE_INFOPLIST_LOCALIZATIONS";

  if (!table.get(localizations).empty() && !table.isYes(localizations))
    command.insert(command.end(),
                   {"--include-partial-info-plist-localizations", "NO"});

  const std::string language = table.get("DEVELOPMENT_LANGUAGE");

  if (!language.empty())
    command.insert(command.end(), {"--development-region", language});

  for (const std::string &flag : table.getList("ASSETCATALOG_OTHER_FLAGS"))
    command.push_back(flag);
}

} // unnamed namespace

bool hasAssetCompiler(const settings::Table &table) {
  return hasInterfaceCompiler(table);
}

Step planAssetCatalogs(const std::vector<std::string> &catalogs,
                       const settings::Table &table,
                       const ExternalProgram &program,
                       const std::string &resources, const std::string &appIcon,
                       const std::string &partialPlist) {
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
  step.command.insert(step.command.end(),
                      {"--compile", step.external.stagedRoot,
                       "--output-partial-info-plist", partialPlist});
  addPlatform(step.command, table);

  if (!appIcon.empty())
    step.command.insert(step.command.end(), {"--app-icon", appIcon});

  addCatalogSettings(step.command, table);

  const std::string standalone =
      table.get("ASSETCATALOG_COMPILER_STANDALONE_ICON_BEHAVIOR");

  if (!standalone.empty() && standalone != "default")
    step.command.insert(step.command.end(),
                        {"--standalone-icon-behavior", standalone});

  if (table.isYes("ASSETCATALOG_COMPILER_INCLUDE_STICKER_CONTENT"))
    step.command.push_back("--include-sticker-content");

  const std::string role =
      table.get("ASSETCATALOG_COMPILER_TARGET_STICKERS_ICON_ROLE");

  if (!role.empty())
    step.command.insert(step.command.end(), {"--stickers-icon-role", role});

  const std::string accent =
      table.get("ASSETCATALOG_COMPILER_GLOBAL_ACCENT_COLOR_NAME");

  if (!accent.empty())
    step.command.insert(step.command.end(), {"--accent-color", accent});

  step.command.insert(
      step.command.end(),
      {"--warnings", "--notices", "--output-format", "human-readable-text"});

  if (program.isOurs && !isStrict(table))
    step.command.push_back("--skip-unsupported");

  step.inputTrees = catalogs;
  step.external.products = {
      {step.external.stagedRoot, resources, ExternalProduct::TREE},
      {partialPlist, std::string(), ExternalProduct::PLIST}};
  step.outputs = {partialPlist};
  return step;
}

bool wantsAssetSymbols(const settings::Table &table) {
  return isYesByDefault(table,
                        "ASSETCATALOG_COMPILER_GENERATE_ASSET_SYMBOLS") &&
         !getBundleIdentifier(table).empty();
}

Step planAssetSymbols(const AssetSymbols &symbols, const settings::Table &table,
                      const ExternalProgram &program) {
  Step step;
  step.kind = "GenerateAssetSymbols";
  step.title = getTitlePath(symbols.header);

  for (const std::string &catalog : symbols.catalogs)
    step.title += " " + getTitlePath(catalog);

  step.dir = table.get("SRCROOT");
  step.toolIdentity = program.identity;
  step.command = program.command;
  step.command.insert(step.command.end(), symbols.catalogs.begin(),
                      symbols.catalogs.end());
  // actool writes nothing but the files of the symbols with these options.
  step.command.insert(step.command.end(),
                      {"--compile", util::getDirName(symbols.header)});
  addPlatform(step.command, table);
  step.command.insert(step.command.end(),
                      {"--bundle-identifier", getBundleIdentifier(table)});

  if (!symbols.swift.empty()) {
    if (!table.isYes(
            "ASSETCATALOG_COMPILER_GENERATE_SWIFT_ASSET_SYMBOL_EXTENSIONS"))
      step.command.insert(step.command.end(),
                          {"--generate-swift-asset-symbol-extensions", "NO"});

    for (const std::string &framework : table.expandList(table.get(
             "ASSETCATALOG_COMPILER_GENERATE_ASSET_SYMBOL_FRAMEWORKS")))
      step.command.insert(
          step.command.end(),
          {"--generate-asset-symbol-framework-support", framework});

    step.command.insert(step.command.end(),
                        {"--generate-swift-asset-symbols", symbols.swift});
  }

  step.command.insert(step.command.end(),
                      {"--generate-objc-asset-symbols", symbols.header,
                       "--generate-asset-symbol-index", symbols.index,
                       "--output-format", "human-readable-text"});

  if (program.isOurs && !isStrict(table))
    step.command.push_back("--skip-unsupported");

  step.inputTrees = symbols.catalogs;
  step.outputs = {symbols.header, symbols.index};

  if (!symbols.swift.empty())
    step.outputs.push_back(symbols.swift);

  step.checksOutputs = true;
  // The sources in all languages can name a symbol.
  step.barrier = true;
  return step;
}

} // namespace plan
