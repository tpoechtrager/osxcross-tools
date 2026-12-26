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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#include "extract/plan.h"

#include <algorithm>

#include "sdk/choose.h"
#include "sdk/path.h"
#include "sdk/platforms.h"

namespace extract {

std::string chooseApp(const std::vector<std::string> &apps) {
  std::vector<std::string> sorted(apps);
  std::sort(sorted.begin(), sorted.end());

  for (const std::string &app : sorted) {
    if (app.find("beta") == std::string::npos)
      return app;
  }

  return sorted.empty() ? std::string() : sorted[0];
}

bool makePlan(const Index &index, const std::vector<std::string> &platforms,
              const std::vector<std::string> &required, Plan &plan,
              std::string &error, const std::string &extension) {
  plan = Plan();
  plan.app = chooseApp(index.apps);
  plan.label = index.label;
  bool toolchainLibcxx = false;
  bool toolchainMan = false;
  std::string missing;

  for (const ToolchainItem &item : index.toolchain) {
    toolchainLibcxx = toolchainLibcxx ||
                      item.entry.path.compare(0, 18, "usr/include/c++/v1") == 0;
    toolchainMan =
        toolchainMan || item.entry.path.compare(0, 13, "usr/share/man") == 0;
  }

  // An old disk image has no application, only installer packages.
  if (plan.app.empty() && index.packages.empty()) {
    error = "there is no Xcode application and no SDK package in the input";
    return false;
  }

  for (const std::string &platform : platforms) {
    std::vector<std::string> directories;
    std::vector<size_t> indexes;
    std::vector<std::pair<std::string, std::string> > links;

    for (size_t i = 0; i < index.directories.size(); i++) {
      const SdkDirectory &directory = index.directories[i];

      if (directory.app == plan.app && directory.platform == platform) {
        directories.push_back(directory.name);
        indexes.push_back(i);
      }
    }

    for (const SdkLink &link : index.links) {
      if (link.app == plan.app && link.platform == platform)
        links.push_back(std::make_pair(link.name, link.target));
    }

    const std::vector<sdk::SdkChoice> choices =
        sdk::chooseSdks(platform, directories, links);

    // An old image has no SDKs directory for macOS but installer packages
    // (MacOSX10.6.pkg), which gen_sdk_package.sh copies as they are.
    if (choices.empty() && platform == "MacOSX" && !index.packages.empty()) {
      for (const PackageFile &package : index.packages) {
        if (!sdk::isSafeFileName(package.name)) {
          error = "the name of the package is not a file name: " + package.name;
          return false;
        }

        OutputPlan output;
        output.platform = platform;
        output.fileName = package.name;
        output.name = package.name.substr(0, package.name.size() - 4);
        output.package = true;
        output.bytes = package.size;
        plan.outputs.push_back(output);
      }

      continue;
    }

    if (choices.empty()) {
      if (std::find(required.begin(), required.end(), platform) !=
          required.end()) {
        missing += missing.empty() ? "" : ", ";
        missing += platform == "MacOSX" ? "macOS" : sdk::optionOf(platform);
      }

      continue;
    }

    for (const sdk::SdkChoice &choice : choices) {
      if (!sdk::isSafeFileName(choice.name)) {
        error = "the name of the SDK is not a file name: " + choice.name;
        return false;
      }

      OutputPlan output;
      output.platform = platform;
      output.name = choice.name;
      output.fileName = choice.name + extension;

      for (size_t i = 0; i < directories.size(); i++) {
        if (directories[i] == choice.physical)
          output.directory = indexes[i];
      }

      const SdkDirectory &directory = index.directories[output.directory];
      output.libcxx = !directory.hasLibcxxVersion;
      output.man = platform == "MacOSX";
      output.ownLibcxx = directory.hasLibcxxVersion;
      output.toolchainLibcxx = toolchainLibcxx;
      output.toolchainMan = toolchainMan;
      output.bytes = directory.bytes;
      plan.outputs.push_back(output);
    }
  }

  if (!missing.empty()) {
    error = "no SDK of " + missing + " found";
    return false;
  }

  // Two SDKs of one Xcode cannot have the same name.
  for (size_t i = 0; i < plan.outputs.size(); i++) {
    for (size_t j = i + 1; j < plan.outputs.size(); j++) {
      if (plan.outputs[i].name == plan.outputs[j].name) {
        error = "two SDKs would be named " + plan.outputs[i].name;
        return false;
      }
    }
  }

  return true;
}

} // namespace extract
