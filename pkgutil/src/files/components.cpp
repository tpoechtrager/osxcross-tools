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
 *  exception for OpenSSL; see pkgutil/COPYING.                        *
 ***********************************************************************/


#include "files/components.h"

#include <algorithm>
#include <utility>

#include "common/base/platform/attributes.h"
#include "common/base/util/bytes.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "common/base/xml/element.h"
#include "common/base/xml/writer.h"
#include "common/crypto/crypto.h"
#include "common/formats/archive/bom.h"
#include "common/formats/package/component-package.h"
#include "common/formats/package/package-info.h"

namespace files {

namespace {

const char *const PayloadName = "Payload";
const char *const LargePayloadName = "LargeSegmentedPayload";

bool endsWithPkg(const std::string &name) {
  return name.size() > 4 && name.compare(name.size() - 4, 4, ".pkg") == 0;
}

std::string shownPath(const package::Tree &tree, size_t index) {
  return "'" + package::printablePath(tree.entries[index].info.path) + "'";
}

// The entry 'name' in the directory 'parent', or package::NoParent.
size_t findChild(const package::Tree &tree, size_t parent,
                 const std::string &name) {
  for (size_t i = 1; i < tree.entries.size(); ++i)
    if (tree.entries[i].parent == parent && tree.entries[i].name == name)
      return i;

  return package::NoParent;
}

// Whether 'index' is in a directory whose name says that it is no component of
// its own.
bool isInMember(const package::Tree &tree, size_t index,
                const std::vector<bool> &isComponent) {
  for (size_t i = tree.entries[index].parent; i != package::NoParent;
       i = tree.entries[i].parent) {
    const std::string &name = tree.entries[i].name;

    if (isComponent[i] || name == "Scripts" || name == PayloadName ||
        name == LargePayloadName)
      return true;
  }

  return false;
}

std::vector<bool> findComponents(const package::Tree &tree) {
  std::vector<bool> isComponent(tree.entries.size(), false);

  if (findChild(tree, 0, "PackageInfo") != package::NoParent) {
    isComponent[0] = true;
    return isComponent;
  }

  for (size_t i = 1; i < tree.entries.size(); ++i)
    isComponent[i] = tree.entries[i].info.type == platform::FILE_DIRECTORY &&
                     endsWithPkg(tree.entries[i].name) &&
                     !isInMember(tree, i, isComponent);

  return isComponent;
}

// The compression for the number that --expand-full recorded on 'directory';
// gzip if there is none. Apple's --flatten-full reads 1 as a plain cpio
// archive, 2 as gzip and 4 as pbzx.
package::PayloadCompression getCompression(const std::string &directory,
                                           const std::string &shown,
                                           ComponentPlan &plan) {
  std::vector<uint8_t> value;

  if (!platform::readEntryAttribute(
          directory, "com.apple.PackageKit.PayloadEncoding", value) ||
      value.empty())
    return package::PAYLOAD_GZIP;

  switch (value[0]) {
  case 1:
    return package::PAYLOAD_NONE;
  case 2:
    return package::PAYLOAD_GZIP;
  case 4:
    return package::PAYLOAD_PBZX;
  default:
    plan.warnings.push_back("the compression of the payload of " + shown +
                            " cannot be written, gzip is used");
    return package::PAYLOAD_GZIP;
  }
}

// The PackageInfo of the entry 'index' with the counts of 'contents'.
bool updatePackageInfo(const package::Tree &tree, size_t index,
                       const package::PayloadContents &contents, bool large,
                       std::vector<uint8_t> &document, std::string &error) {
  platform::FileReader reader;
  const uint64_t size = tree.entries[index].info.size;
  std::vector<uint8_t> old(static_cast<size_t>(
      std::min<uint64_t>(size, package::MaxPackageInfoSize)));
  size_t count = 0;
  error = "cannot read " + shownPath(tree, index);

  if (size > package::MaxPackageInfoSize ||
      !package::openEntry(tree, index, reader) ||
      !reader.read(0, old.data(), old.size(), count) || count != old.size())
    return false;

  xml::Element root;
  xml::Error parseError;
  error = shownPath(tree, index) + " is not a <pkg-info> document";

  if (!xml::parse(reinterpret_cast<const char *>(old.data()), old.size(),
                  xml::Settings(), root, parseError) ||
      root.name != "pkg-info")
    return false;

  size_t position = 0;

  while (position < root.children.size() &&
         root.children[position].name != "payload")
    ++position;

  if (position == root.children.size()) {
    xml::Element payload;
    payload.name = "payload";
    root.children.insert(root.children.begin(), payload);
    position = 0;
  }

  std::vector<std::pair<std::string, std::string> > values = {
      {"numberOfFiles", std::to_string(contents.numberOfFiles)},
      {"installKBytes", std::to_string(contents.installKBytes)}};

  if (large)
    values.push_back({"large-segmented", "true"});

  for (const auto &value : values) {
    auto &attributes = root.children[position].attributes;
    auto found = attributes.begin();

    while (found != attributes.end() && found->first != value.first)
      ++found;

    if (found == attributes.end())
      attributes.push_back(value);
    else
      found->second = value.second;
  }

  xml::WriteSettings settings;
  settings.indent = "    ";
  std::string text;

  if (!xml::write(root, settings, text, error))
    return false;

  document.assign(text.begin(), text.end());
  return true;
}

void addBytes(ComponentPlan &plan, size_t component, size_t index,
              const std::string &name, std::vector<uint8_t> data) {
  ComponentMember member = {component, index, name, nullptr, nullptr};
  member.bytes =
      std::make_shared<const std::vector<uint8_t> >(std::move(data));
  plan.members.push_back(member);
}

// Whether the PackageInfo declares a LargeSegmentedPayload.
bool isLarge(const package::Tree &tree, size_t index) {
  platform::FileReader reader;
  const uint64_t size = tree.entries[index].info.size;

  if (size > package::MaxPackageInfoSize ||
      !package::openEntry(tree, index, reader))
    return false;

  std::vector<uint8_t> document(static_cast<size_t>(size));
  size_t count = 0;
  package::PackageInfo info;
  std::string ignored;
  return reader.read(0, document.data(), document.size(), count) &&
         count == document.size() &&
         package::readPackageInfo(document, info, ignored) &&
         info.largeSegmented;
}

bool planComponent(const package::Tree &tree, size_t component, int64_t time,
                   const std::string &stagingDirectory,
                   const platform::SignalBlock &block, ComponentPlan &plan,
                   std::string &error) {
  size_t info = package::NoParent, bom = package::NoParent;
  size_t payload = package::NoParent;

  for (size_t i = 1; i < tree.entries.size(); ++i) {
    const package::Entry &entry = tree.entries[i];

    if (entry.parent != component)
      continue;

    const platform::FileType type = entry.info.type;

    if (entry.name == "PackageInfo") {
      info = i;
    } else if (entry.name == "Bom") {
      bom = i;
    } else if (entry.name == PayloadName || entry.name == LargePayloadName) {
      if (type != platform::FILE_DIRECTORY) {
        error = shownPath(tree, i) + " is not a directory";
        return false;
      }

      if (payload != package::NoParent) {
        error = shownPath(tree, payload) + " and " + shownPath(tree, i) +
                " are both there";
        return false;
      }

      payload = i;
    } else if (entry.name != "Scripts") {
      plan.leftOut.push_back(i);
      plan.warnings.push_back(shownPath(tree, i) +
                              " is no part of a component and is left out");
    }
  }

  if (info == package::NoParent ||
      tree.entries[info].info.type != platform::FILE_REGULAR) {
    error = shownPath(tree, component) + " has no PackageInfo file";
    return false;
  }

  if (payload == package::NoParent) {
    if (bom != package::NoParent)
      plan.leftOut.push_back(bom);

    return true;
  }

  const platform::TreeEntry &directory = tree.entries[payload].info;
  const std::string componentPath =
      component ? util::joinPath(tree.root,
                                 tree.entries[component].info.path)
                : tree.root;
  const bool large = tree.entries[payload].name == LargePayloadName ||
                     isLarge(tree, info);
  package::Tree files;
  std::string refusal;

  if (!package::collectTree(util::joinPath(tree.root, directory.path),
                            package::TreeRules(), files, refusal, error)) {
    if (!refusal.empty())
      error = refusal;

    return false;
  }

  // Apple's tool writes a large payload with gzip too.
  const package::PayloadCompression compression =
      large ? package::PAYLOAD_GZIP
            : getCompression(componentPath, shownPath(tree, component), plan);
  const std::shared_ptr<package::StagedFile> staged =
      std::make_shared<package::StagedFile>(block);
  package::PayloadContents contents;

  if (!staged->create(stagingDirectory, error) ||
      !package::packPayload(
          files,
          package::makePayloadSettings(package::OWNERSHIP_PRESERVE_OTHER, time),
          compression, *staged, contents, error) ||
      !staged->finish(error))
    return false;

  std::vector<uint8_t> bomData, document;

  if (!archive::writeBom(contents.bom, contents.totals, bomData, error) ||
      !updatePackageInfo(tree, info, contents, large, document, error))
    return false;

  addBytes(plan, component, bom, "Bom", std::move(bomData));
  plan.members.push_back({component, payload,
                          large ? LargePayloadName : PayloadName, nullptr,
                          staged});
  addBytes(plan, component, info, "PackageInfo", std::move(document));
  return true;
}

} // unnamed namespace

bool planComponents(const package::Tree &tree, int64_t time,
                    const std::string &stagingDirectory,
                    const platform::SignalBlock &block, ComponentPlan &plan,
                    std::string &error) {
  const std::vector<bool> isComponent = findComponents(tree);

  // The files of another Payload directory would be missing from a payload.
  for (size_t i = 1; i < tree.entries.size(); ++i) {
    const package::Entry &entry = tree.entries[i];

    if (entry.name == PayloadName &&
        entry.info.type == platform::FILE_DIRECTORY &&
        !isComponent[entry.parent] && !isInMember(tree, i, isComponent)) {
      error = shownPath(tree, i) + " is in a directory that is no component";
      return false;
    }
  }

  for (size_t i = 0; i < tree.entries.size(); ++i)
    if (isComponent[i] &&
        !planComponent(tree, i, time, stagingDirectory, block, plan, error))
      return false;

  return true;
}

} // namespace files
