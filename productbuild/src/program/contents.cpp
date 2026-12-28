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

#include "program/contents.h"

#include <algorithm>

#include "common/base/util/file.h"
#include "common/formats/package/paths.h"
#include "common/formats/package/requirements.h"
#include "program/messages.h"

namespace program {

namespace {

// What productbuild writes as generator-version in PackageInfo.
const char *const Generator = "osxcross-tools productbuild";

// The place of the packages of a kind in the product: Apple's productbuild
// lists components first, then packages, content and roots, whatever the
// command line says.
int rankOf(Input::Kind kind) {
  switch (kind) {
  case Input::COMPONENT:
    return 0;
  case Input::PACKAGE:
    return 1;
  case Input::CONTENT:
    return 2;
  case Input::ROOT:
    break;
  }

  return 3;
}

// The oldest system that installs a large payload.
const char *const LargePayloadMinimum = "12.0";

// The message of a folder that cannot be packed, or empty. 'name' names it
// and 'missing' and 'notDirectory' are the messages of such a path.
std::string checkFolder(const Options &options, const std::string &path,
                        const std::string &name, const std::string &missing,
                        const std::string &notDirectory) {
  switch (package::checkPackedFolder(path, options.output)) {
  case package::FOLDER_UNSUPPORTED:
    return "packing a folder (" + name + ") does not work on Windows, which "
           "has no executable bit.";
  case package::FOLDER_MISSING:
    return missing;
  case package::FOLDER_NOT_DIRECTORY:
    return notDirectory;
  case package::FOLDER_HOLDS_OUTPUT:
    return "the product cannot be written into the packed " + name +
           " folder.";
  case package::FOLDER_USABLE:
    break;
  }

  return std::string();
}

} // unnamed namespace

const package::PackageInfo &Contents::Part::getInfo() const {
  if (imported)
    return imported->getInfo();

  return packed ? packed->getInfo() : direct->settings.info;
}

std::string Contents::importPackage(Part &part) const {
  const std::string &path = part.input.path;
  platform::FileInfo info;

  if (!platform::getFileInfo(path, true, info))
    return "Specified package path \"" + path + "\" does not exist.";

  part.name = util::getBaseName(platform::normalizePath(path));
  part.imported.reset(new package::ImportedComponent);
  std::string error;

  switch (part.imported->open(path, error)) {
  case package::IMPORT_PRODUCT_ARCHIVE:
    return "\"" + path + "\" is a product archive, not a component package.";
  case package::IMPORT_FAILED:
    return "Package at \"" + path + "\" is not valid: " + error;
  case package::IMPORT_OK:
    break;
  }

  return std::string();
}

std::string Contents::readComponent(const Options &options,
                                    const package::FileList &secrets,
                                    Part &part, std::ostream &out) const {
  const std::string &path = part.input.path;
  const std::string unusable = "The component at \"" + path +
                               "\" does not exist or is not a directory.";
  const std::string message =
      checkFolder(options, path, "component", unusable, unusable);

  if (!message.empty())
    return message;

  part.direct.reset(new package::DirectComponent);
  std::string error;

  switch (package::readDirectComponent(path, *part.direct, error,
                                       secrets)) {
  case package::DIRECT_NOT_A_BUNDLE:
    return "The component at \"" + path + "\" is not a bundle.";
  case package::DIRECT_FAILED:
    return "Cannot add the component at \"" + path + "\". (" + error + ")";
  case package::DIRECT_OK:
    break;
  }

  package::PackageInfo &info = part.direct->settings.info;

  for (const Part &other : parts) {
    if (&other != &part && other.input.kind == Input::COMPONENT &&
        other.getInfo().identifier == info.identifier)
      return "The bundle at \"" + path + "\" has bundle identifier \"" +
             info.identifier + "\", which is not unique for this product.";
  }

  if (!options.quiet) {
    out << "productbuild: Adding component at "
        << platform::getAbsolutePath(path) << "\n";

    if (part.input.location.empty())
      out << "productbuild: Inferred install-location of "
          << info.installLocation << "\n";
  }

  return std::string();
}

std::string Contents::readRoot(const Options &options,
                               const package::FileList &secrets, Part &part,
                               std::ostream &out) const {
  const std::string &path = part.input.path;
  const std::string message = checkFolder(
      options, path, "root",
      "Specified root path \"" + path + "\" does not exist.",
      "Specified root path \"" + path + "\" is not a directory.");

  if (!message.empty())
    return message;

  part.direct.reset(new package::DirectComponent);
  std::string error;
  const bool content = part.input.kind == Input::CONTENT;

  if (!(content ? package::readDirectContent
                : package::readDirectRoot)(path, *part.direct, error, secrets))
    return std::string("Cannot add the ") + (content ? "content" : "root") +
           " at \"" + path + "\". (" + error + ")";

  if (!options.quiet) {
    for (const package::BundleRecord &bundle :
         part.direct->settings.info.bundles)
      out << "productbuild: Adding component at " << bundle.path.substr(2)
          << "\n";
  }

  return std::string();
}

std::string Contents::read(const Options &options,
                           const package::FileList &secrets,
                           std::ostream &out, std::ostream &err) {
  largePayload = options.largePayload;

  if (largePayload && !options.quiet &&
      std::any_of(options.inputs.begin(), options.inputs.end(),
                  [](const Input &input) {
                    return input.kind != Input::PACKAGE;
                  }))
    out << "productbuild: Enforcing a mandated minimum OS version of ("
        << LargePayloadMinimum << ") because large payloads is turned on.\n";

  for (const Input &input : options.inputs) {
    parts.emplace_back();
    Part &part = parts.back();
    part.input = input;
    const std::string message =
        input.kind == Input::PACKAGE
            ? importPackage(part)
            : input.kind == Input::COMPONENT
                  ? readComponent(options, secrets, part, out)
                  : readRoot(options, secrets, part, out);

    if (!message.empty())
      return message;

    if (part.imported && part.getInfo().largeSegmented && !options.quiet)
      out << "productbuild: Large payloads is turned on for a package that "
             "was provided. macOS "
          << LargePayloadMinimum
          << " will be required as a minimum for installation.\n";

    if (part.direct) {
      for (const std::string &warning : part.direct->tree.warnings)
        warn(err, warning);

      part.name = part.direct->settings.info.identifier + ".pkg";

      if (!input.location.empty()) {
        part.direct->settings.info.hasInstallLocation = true;
        part.direct->settings.info.installLocation = input.location;
      }
    }
  }

  std::stable_sort(parts.begin(), parts.end(),
                   [](const Part &a, const Part &b) {
                     return rankOf(a.input.kind) < rankOf(b.input.kind);
                   });

  if (largePayload && !options.quiet &&
      std::any_of(parts.begin(), parts.end(),
                  [](const Part &part) { return part.direct != nullptr; }))
    out << "productbuild: A minimum system version of macOS "
        << LargePayloadMinimum
        << " is being set on the package in order to support large "
           "payloads.\n";

  return std::string();
}

std::string Contents::pack(const Options &options, int64_t time,
                           const std::string &stagingDirectory,
                           const platform::SignalBlock &block) {
  // --component-compression auto goes by the first component for all.
  const std::string minimum = options.componentCompression == "auto"
                                  ? getComponentMinimum()
                                  : std::string();

  for (Part &part : parts) {
    if (!part.direct)
      continue;

    package::ComponentSettings &settings = part.direct->settings;
    settings.info.generatorVersion = Generator;
    settings.payloadSettings = package::makePayloadSettings(
        package::OWNERSHIP_RECOMMENDED, time);

    if (!minimum.empty()) {
      settings.info.minimumSystemVersion = minimum;

      if (!package::isLowerVersion(minimum, "10.10"))
        settings.compression = package::PAYLOAD_PBZX;
    }

    if (largePayload) {
      settings.payloadSettings.largePayload = true;

      if (minimum.empty() ||
          package::isLowerVersion(minimum, LargePayloadMinimum))
        settings.info.minimumSystemVersion = LargePayloadMinimum;
    }

    if (options.componentCompression == "none")
      settings.compression = package::PAYLOAD_NONE;

    part.packed.reset(new package::ComponentPackage);
    std::string error;

    if (!part.packed->prepare(settings, stagingDirectory, block, error))
      return "Cannot add \"" + part.input.path + "\". (" + error + ")";
  }

  return std::string();
}

const package::DirectComponent *Contents::findFirstComponent() const {
  for (const Part &part : parts) {
    if (part.input.kind == Input::COMPONENT)
      return part.direct.get();
  }

  return nullptr;
}

std::string Contents::getComponentMinimum() const {
  const package::DirectComponent *first = findFirstComponent();
  return first ? first->minimumSystemVersion : std::string();
}

std::string Contents::getProvidedMinimum() const {
  std::string minimum;

  for (const Part &part : parts) {
    if (!part.imported)
      continue;

    std::string version = part.getInfo().minimumSystemVersion;

    if (part.getInfo().largeSegmented &&
        (version.empty() ||
         package::isLowerVersion(version, LargePayloadMinimum)))
      version = LargePayloadMinimum;

    if (!version.empty() &&
        (minimum.empty() || package::isLowerVersion(minimum, version)))
      minimum = version;
  }

  return minimum;
}

std::string Contents::getPackageMinimum() const {
  const std::string minimum = getProvidedMinimum();

  if (largePayload &&
      std::any_of(parts.begin(), parts.end(),
                  [](const Part &part) { return part.direct != nullptr; }) &&
      (minimum.empty() ||
       package::isLowerVersion(minimum, LargePayloadMinimum)))
    return LargePayloadMinimum;

  return minimum;
}

void Contents::describe(const Options &options,
                        package::DistributionSettings &settings) const {
  const package::DirectComponent *first = findFirstComponent();

  if (first) {
    settings.fromComponent = true;
    settings.title = first->title;
    settings.componentVersion = first->shortVersion.text;
    settings.architectures = first->architectures;
    settings.productId = first->settings.info.identifier;
    settings.productVersion = first->shortVersion.text;
  }

  // A synthesized Distribution takes neither --identifier nor --version.
  if (!options.synthesize) {
    if (!options.identifier.empty())
      settings.productId = options.identifier;

    if (!options.productVersion.empty())
      settings.productVersion = options.productVersion;
  }

  for (const Part &part : parts) {
    const package::PackageInfo &info = part.getInfo();
    package::DistributionPackage entry;
    entry.identifier = info.identifier;
    entry.version = info.version.empty() ? "0" : info.version;
    entry.file = part.name;
    entry.location = part.input.location;

    if (part.input.kind == Input::COMPONENT)
      entry.title = part.direct->title;
    else if (part.input.kind != Input::PACKAGE)
      entry.title = settings.title;

    // A synthesized Distribution says nothing of the contents.
    entry.hasContents = !options.synthesize;
    entry.installKBytes = info.installKBytes;
    entry.bundles = info.bundles;
    settings.packages.push_back(entry);
  }
}

std::vector<package::ProductComponent> Contents::getMembers() const {
  std::vector<package::ProductComponent> members;

  for (const Part &part : parts) {
    if (part.imported)
      members.push_back({part.name, part.imported.get()});
    else
      members.push_back({part.name, part.packed.get()});
  }

  return members;
}

package::FileList Contents::getIdentities() const {
  package::FileList identities;

  for (const Part &part : parts) {
    uint64_t device = 0, file = 0;

    if (part.imported && part.imported->getIdentity(device, file))
      identities.push_back(std::make_pair(device, file));
  }

  return identities;
}

} // namespace program
