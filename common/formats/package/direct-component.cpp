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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#include "common/formats/package/direct-component.h"

#include <algorithm>

#include "common/base/macho/file.h"
#include "common/base/macho/macho.h"
#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/formats/package/bundles.h"
#include "common/formats/package/component-properties.h"
#include "common/formats/package/payload.h"

namespace package {

namespace {

TreeRules makeRules(const FileList &secrets) {
  TreeRules rules;
  rules.secrets = secrets;
  rules.accept = acceptPayloadEntry;
  return rules;
}

// The processor types that hostArchitectures can name, of the program that
// 'index' is; none for another file.
std::vector<std::string> readArchitectures(const Tree &tree, size_t index) {
  std::vector<std::string> names;
  platform::FileReader reader;

  if (index == 0 || !openEntry(tree, index, reader))
    return names;

  std::vector<uint8_t> header(static_cast<size_t>(std::min<uint64_t>(
      reader.getSize(), macho::MaxContainerHeaderSize)));
  size_t count = 0;
  macho::Container container;
  std::string ignored;

  if (header.empty() ||
      !reader.read(0, header.data(), header.size(), count) ||
      !macho::parseContainerHeader(header.data(), count, reader.getSize(),
                                   container, ignored))
    return names;

  const std::pair<uint32_t, const char *> known[] = {
      {macho::CPUTypeARM64, "arm64"}, {macho::CPUTypeX8664, "x86_64"}};

  for (const auto &type : known) {
    for (const macho::Slice &slice : container.slices) {
      if (slice.cpuType == type.first) {
        names.push_back(type.second);
        break;
      }
    }
  }

  return names;
}

} // unnamed namespace

DirectResult readDirectComponent(const std::string &path,
                                 DirectComponent &component,
                                 std::string &error, const FileList &secrets) {
  ComponentLocations locations;
  std::vector<Bundle> bundles;
  std::string refusal;

  if (!locateComponents({path}, locations, refusal, error) ||
      !collectComponentTree(locations, makeRules(secrets), component.tree,
                            refusal, error)) {
    if (!refusal.empty())
      error = refusal;

    return DIRECT_FAILED;
  }

  if (!findBundles(component.tree, bundles, error))
    return DIRECT_FAILED;

  const auto found = std::find_if(
      bundles.begin(), bundles.end(), [&](const Bundle &bundle) {
        return bundle.path == locations.paths.front();
      });

  if (found == bundles.end() || found->id.empty()) {
    error.clear();
    return DIRECT_NOT_A_BUNDLE;
  }

  // The identifier names the package in the product.
  if (found->id.find('/') != std::string::npos) {
    error = "the bundle identifier \"" + found->id + "\" has a slash";
    return DIRECT_FAILED;
  }

  PackageInfo &info = component.settings.info;
  info.identifier = found->id;
  info.version = packageVersion(*found);
  info.hasInstallLocation = true;
  info.installLocation = locations.root;
  info.preserveXattr = true;
  addComponentBundles({*found}, info);
  component.settings.payload = &component.tree;

  component.shortVersion = found->shortVersion;
  component.title = found->title;
  component.minimumSystemVersion = found->minimumSystemVersion;
  component.architectures =
      readArchitectures(component.tree, found->executable);
  return DIRECT_OK;
}

bool readDirectRoot(const std::string &path, DirectComponent &component,
                    std::string &error, const FileList &secrets) {
  std::vector<Bundle> bundles;

  if (!readDirectContent(path, component, error, secrets) ||
      !findBundles(component.tree, bundles, error))
    return false;

  PackageInfo &info = component.settings.info;
  info.contentType.clear();
  return applyComponentProperties(defaultComponentProperties(bundles),
                                  component.tree, bundles, info, error);
}

bool readDirectContent(const std::string &path, DirectComponent &component,
                       std::string &error, const FileList &secrets) {
  std::string refusal;

  if (!collectTree(path, makeRules(secrets), component.tree, refusal, error)) {
    if (!refusal.empty())
      error = refusal;

    return false;
  }

  PackageInfo &info = component.settings.info;
  info.identifier = util::getBaseName(
      platform::getAbsolutePath(platform::normalizePath(path)));
  info.version = "0";
  info.contentType = "in-app";
  component.settings.payload = &component.tree;
  return true;
}

} // namespace package
