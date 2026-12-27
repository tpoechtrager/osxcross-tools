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
 *  exception for OpenSSL; see productbuild/COPYING.                   *
 ***********************************************************************/

#include "program/supplied.h"

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "common/formats/package/package-search.h"
#include "common/formats/package/resources.h"
#include "program/messages.h"

namespace program {

void SuppliedProduct::addIdentity(const std::string &path) {
  platform::FileInfo info;

  if (platform::getFileInfo(path, true, info))
    identities.push_back(std::make_pair(info.device, info.file));
}

std::string SuppliedProduct::addPackage(const Options &options,
                                        const std::string &id) {
  std::string url, path, error;

  if (!distribution.getUrl(id, url))
    return "No URL for pkg-ref \"" + id + "\".";

  if (!package::findPackage(url, options.packagePaths, path, error))
    return util::toSentence(error);

  std::unique_ptr<package::ImportedComponent> component(
      new package::ImportedComponent);

  switch (component->open(path, error)) {
  case package::IMPORT_PRODUCT_ARCHIVE:
    return "\"" + path + "\" is a product archive, not a component package.";
  case package::IMPORT_FAILED:
    return "Package at \"" + path + "\" is not valid: " + error;
  case package::IMPORT_OK:
    break;
  }

  const package::PackageInfo info = component->getInfo();
  package::DistributionPackage entry;
  entry.identifier = info.identifier;
  entry.version = info.version.empty() ? "0" : info.version;
  entry.file = util::getBaseName(path);

  Member member;
  component->getIdentity(member.identity.first, member.identity.second);

  // Two ids may name one file, which goes in once, under its first name.
  for (const Member &other : members) {
    if (other.identity == member.identity)
      entry.file = other.name;
  }
  entry.installKBytes = info.installKBytes;
  entry.bundles = info.bundles;

  if (!distribution.setPackage(id, entry, error))
    return util::toSentence(error);

  member.name = entry.file;

  for (const Member &other : members) {
    if (other.identity == member.identity)
      return std::string();
  }

  identities.push_back(member.identity);
  member.component = std::move(component);
  members.push_back(std::move(member));
  return std::string();
}

std::string SuppliedProduct::addResources(const Options &options,
                                          const package::FileList &secrets) {
  platform::FileInfo info;

  if (!platform::getFileInfo(options.resources, true, info) ||
      info.type != platform::FILE_DIRECTORY)
    return "Specified resources path \"" + options.resources +
           "\" is not a directory.";

  std::vector<std::string> references = distribution.getResourceFiles();
  std::string error;

  if (!package::findResources(options.resources, references, resources, error))
    return util::toSentence(error);

  for (size_t i = 0; i < references.size(); ++i)
    distribution.setResourceFile(i, references[i]);

  for (const package::Resource &resource : resources) {
    platform::FileInfo file;

    if (platform::getFileInfo(resource.path, true, file) &&
        package::containsFile(secrets, file.device, file.file))
      return "The resource \"" + resource.path +
             "\" is read to sign the product and cannot be part of it.";

    addIdentity(resource.path);
  }

  return std::string();
}

std::string SuppliedProduct::read(const Options &options,
                                  const package::FileList &secrets,
                                  std::ostream &err) {
  util::Bytes data;
  const std::string failed =
      "Could not read \"" + options.distribution + "\".";

  if (!util::readRegularFile(options.distribution, data))
    return failed;

  addIdentity(options.distribution);
  std::string error;

  if (!distribution.read(util::toString(data), error))
    return failed + " (" + error + ")";

  const std::vector<std::string> ids = distribution.getPackageIds(options.ui);

  if (ids.empty() && !options.ui.empty())
    warn(err, "No package is chosen for the ui \"" + options.ui + "\"");

  for (const std::string &id : ids) {
    const std::string message = addPackage(options, id);

    if (!message.empty())
      return message;
  }

  if (!options.resources.empty()) {
    const std::string message = addResources(options, secrets);

    if (!message.empty())
      return message;
  }

  if (!options.identifier.empty() || !options.productVersion.empty())
    distribution.addProduct(options.identifier, options.productVersion);

  if (!distribution.write(document, error))
    return failed + " (" + error + ")";

  return std::string();
}

std::vector<package::ProductComponent> SuppliedProduct::getMembers() const {
  std::vector<package::ProductComponent> components;

  for (const Member &member : members)
    components.push_back({member.name, member.component.get()});

  return components;
}

} // namespace program
