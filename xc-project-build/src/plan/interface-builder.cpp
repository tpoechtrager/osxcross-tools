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


#include "plan/interface-builder.h"

#include <algorithm>
#include <iterator>

#include "common/base/util/bytes.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "common/crypto/md5.h"
#include "plan/paths.h"

namespace plan {
namespace {

// Where the steps of a target work.
std::string getScratch(const settings::Table &table, const std::string &id) {
  return util::joinPath(table.get("TARGET_TEMP_DIR"), "external/" + id);
}

std::string inFolder(const std::string &folder, const std::string &name) {
  return folder.empty() ? name : folder + "/" + name;
}

bool isMacCatalyst(const settings::Table &table) {
  return table.isYes("IS_MACCATALYST");
}

// The entries of TARGETED_DEVICE_FAMILY.
std::vector<std::string> getFamilies(const settings::Table &table) {
  const std::string families = table.get("TARGETED_DEVICE_FAMILY");
  std::vector<std::string> entries;

  for (size_t start = 0; start < families.size();) {
    size_t end = families.find(',', start);

    if (end == std::string::npos)
      end = families.size();

    entries.push_back(
        util::trimSpace(families.substr(start, end - start)));
    start = end + 1;
  }

  return entries;
}

// The suffixes of the IBC_ and IBSC_ settings that are passed on.
const char *const PassedSettings[] = {
    "ERRORS",     "WARNINGS",    "NOTICES",
    "MODULE",     "OTHER_FLAGS", "FLATTEN_NIBS",
    "COMPILER_AUTO_ACTIVATE_CUSTOM_FONTS"};

bool isYesByDefault(const settings::Table &table, const std::string &name) {
  return !table.isDefined(name) || table.isYes(name);
}

// The options of every call, with the settings that start with prefix, in the
// order of Xcode.
std::vector<std::string> getOptions(const settings::Table &table,
                                    const std::string &prefix,
                                    const ExternalProgram &program,
                                    const std::string &partialPlist) {
  std::vector<std::string> command = program.command;

  if (!isYesByDefault(table, prefix + "FLATTEN_NIBS"))
    command.insert(command.end(), {"--flatten", "NO"});

  for (const std::string &flag : table.getList(prefix + "OTHER_FLAGS"))
    command.push_back(flag);

  if (isYesByDefault(table, prefix + "ERRORS"))
    command.push_back("--errors");

  if (isYesByDefault(table, prefix + "WARNINGS"))
    command.push_back("--warnings");

  if (isYesByDefault(table, prefix + "NOTICES"))
    command.push_back("--notices");

  std::string module = table.get(prefix + "MODULE");

  if (module.empty())
    module = table.get("PRODUCT_MODULE_NAME");

  command.insert(command.end(), {"--module", module});

  if (!partialPlist.empty()) {
    command.insert(command.end(),
                   {"--output-partial-info-plist", partialPlist});

    if (isYesByDefault(table, prefix + "COMPILER_AUTO_ACTIVATE_CUSTOM_FONTS"))
      command.push_back("--auto-activate-custom-fonts");
  }

  for (const std::string &device : getTargetDevices(table))
    command.insert(command.end(), {"--target-device", device});

  const bool mac =
      table.get("PLATFORM_NAME") == "macosx" && !isMacCatalyst(table);
  command.insert(command.end(),
                 {"--minimum-deployment-target",
                  table.get(mac ? "MACOSX_DEPLOYMENT_TARGET"
                                : "IPHONEOS_DEPLOYMENT_TARGET"),
                  "--output-format", "human-readable-text"});

  if (isMacCatalyst(table))
    command.insert(command.end(), {"--platform", "macosx"});

  return command;
}

Step makeStep(const std::string &kind, const std::string &title,
              const settings::Table &table, const ExternalProgram &program,
              const std::string &scratch) {
  Step step;
  step.kind = kind;
  step.title = title;
  step.dir = table.get("SRCROOT");
  step.toolIdentity = program.identity;
  step.external.scratch = scratch;
  step.external.stagedRoot = scratch + "/out";
  step.external.manifest = scratch + ".published";
  step.external.searchPath = program.searchPath;
  return step;
}

// The string files of a file, relative to the resources folder.
std::vector<std::string> getStringNames(const InterfaceFile &file) {
  std::vector<std::string> names;

  for (const auto &strings : file.strings)
    names.push_back(strings.first + ".lproj/" + getStem(file.source) +
                    ".strings");

  return names;
}

} // unnamed namespace

std::vector<std::string> getTargetDevices(const settings::Table &table) {
  const std::vector<std::string> families = getFamilies(table);

  // 6 in the families of a Mac Catalyst app is the Mac idiom.
  if (isMacCatalyst(table)) {
    const bool mac = std::find(families.begin(), families.end(), "6") !=
                     families.end();
    return {mac ? "mac" : "ipad"};
  }

  if (table.get("PLATFORM_NAME") == "macosx")
    return {"mac"};

  std::vector<std::string> devices;

  for (const std::string &family : families) {
    if (family == "1")
      devices.push_back("iphone");
    else if (family == "2")
      devices.push_back("ipad");
  }

  if (devices.empty())
    devices.push_back("iphone");

  return devices;
}

bool hasInterfaceCompiler(const settings::Table &table) {
  const std::string platform = table.get("PLATFORM_NAME");
  return platform == "macosx" || platform == "iphoneos" ||
         platform == "iphonesimulator";
}

std::vector<std::string>
getIgnoredInterfaceSettings(const settings::Table &table) {
  std::vector<std::string> ignored;

  for (const std::string &name : table.getNames()) {
    for (const std::string prefix : {"IBC_", "IBSC_"}) {
      if (!util::startsWith(name, prefix) ||
          name == InterfaceBuilderTool.setting)
        continue;

      const std::string suffix = name.substr(prefix.size());

      if (std::find(std::begin(PassedSettings), std::end(PassedSettings),
                    suffix) == std::end(PassedSettings))
        ignored.push_back(name);
    }
  }

  return ignored;
}

std::string getCompiledName(const InterfaceFile &file) {
  return inFolder(file.lproj, getStem(file.source) +
                                  (file.storyboard ? ".storyboardc" : ".nib"));
}

Step planInterfaceCompile(const InterfaceFile &file,
                          const settings::Table &table,
                          const ExternalProgram &program,
                          const std::string &resources) {
  const std::string scratch = getScratch(
      table, util::toHex(util::toBytes(crypto::md5(file.source))));
  Step step = makeStep(file.storyboard ? "CompileStoryboard" : "CompileXIB",
                       getTitlePath(file.source), table, program, scratch);
  const std::string partial = scratch + "/PartialInfo.plist";
  const std::string staged =
      util::joinPath(step.external.stagedRoot, getCompiledName(file));
  step.command = getOptions(table, file.storyboard ? "IBSC_" : "IBC_",
                            program, partial);
  step.inputs = {file.source};

  for (const auto &strings : file.strings) {
    step.command.insert(step.command.end(),
                        {"--companion-strings-file",
                         strings.first + ":" + strings.second});
    step.inputs.push_back(strings.second);
  }

  if (file.storyboard) {
    step.command.insert(step.command.end(),
                        {file.source, "--compilation-directory",
                         util::getDirName(staged)});
    step.external.products = {
        {staged, std::string(), ExternalProduct::STORYBOARDC}};
    step.outputs = {staged};
  } else {
    const std::string path =
        util::joinPath(resources, getCompiledName(file));
    step.command.insert(step.command.end(), {"--compile", staged, file.source});
    step.external.products = {{staged, path, ExternalProduct::NIB}};
    step.external.publishRoot = resources;
    step.external.strings = getStringNames(file);
    step.outputs = {path};

    for (const std::string &name : step.external.strings)
      step.outputs.push_back(util::joinPath(resources, name));
  }

  step.external.products.push_back(
      {partial, std::string(), ExternalProduct::PLIST});
  step.outputs.push_back(partial);
  return step;
}

Step planStoryboardLink(const std::vector<InterfaceFile> &files,
                        const std::vector<Step> &compiles,
                        const settings::Table &table,
                        const ExternalProgram &program,
                        const std::string &resources) {
  const std::string scratch = getScratch(table, "link");
  Step step = makeStep("LinkStoryboards", getTitlePath(resources), table,
                       program, scratch);
  step.command = getOptions(table, "IBSC_", program, std::string());
  step.command.insert(step.command.end(),
                      {"--link", step.external.stagedRoot});
  step.external.publishRoot = resources;

  for (size_t i = 0; i < files.size(); ++i) {
    const std::string compiled = compiles[i].external.products[0].staged;
    const std::string name = getCompiledName(files[i]);
    step.command.push_back(compiled);
    step.inputs.push_back(compiled);
    step.external.products.push_back(
        {util::joinPath(step.external.stagedRoot, name),
         util::joinPath(resources, name), ExternalProduct::STORYBOARDC});
    step.outputs.push_back(util::joinPath(resources, name));
    const std::vector<std::string> strings = getStringNames(files[i]);
    step.external.strings.insert(step.external.strings.end(), strings.begin(),
                                 strings.end());
  }

  for (const std::string &name : step.external.strings)
    step.outputs.push_back(util::joinPath(resources, name));

  return step;
}

} // namespace plan
