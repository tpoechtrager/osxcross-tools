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

#include "program/program.h"

#include <memory>

#include "common/base/platform/platform.h"
#include "common/base/util/build-info.h"
#include "common/base/util/file.h"
#include "common/base/util/signing-time.h"
#include "common/formats/archive/xar-writer.h"
#include "common/formats/package/component-import.h"
#include "common/formats/package/distribution.h"
#include "common/formats/package/output.h"
#include "common/formats/package/paths.h"
#include "common/formats/package/product-archive.h"
#include "common/formats/package/requirements.h"
#include "common/formats/package/signing.h"
#include "program/messages.h"
#include "program/options.h"

namespace program {

namespace {

typedef std::vector<std::unique_ptr<package::ImportedComponent> > Components;

// The message of an output that cannot be used, or empty.
std::string checkOutput(const std::string &output) {
  switch (package::checkOutputPath(output)) {
  case package::OUTPUT_WITHOUT_DIRECTORY:
    return "directory \"" + package::getOutputDirectory(output) +
           "\" does not exist for writing \"" + util::getBaseName(output) +
           "\".";
  case package::OUTPUT_IS_DIRECTORY:
    return "output path \"" + output +
           "\" is a directory; specify a path to the archive to be written.";
  case package::OUTPUT_IS_SYMLINK:
    return "output path \"" + output + "\" is a symbolic link.";
  case package::OUTPUT_USABLE:
    break;
  }

  return std::string();
}

// Reads the packages of the options. Returns the message of a failure, or
// empty.
std::string openPackages(const Options &options, Components &components) {
  for (const Input &input : options.packages) {
    platform::FileInfo info;

    if (!platform::getFileInfo(input.path, true, info))
      return "Specified package path \"" + input.path + "\" does not exist.";

    components.emplace_back(new package::ImportedComponent);
    std::string error;

    switch (components.back()->open(input.path, error)) {
    case package::IMPORT_PRODUCT_ARCHIVE:
      return "\"" + input.path +
             "\" is a product archive, not a component package.";
    case package::IMPORT_FAILED:
      return "Package at \"" + input.path + "\" is not valid: " + error;
    case package::IMPORT_OK:
      break;
    }
  }

  return std::string();
}

std::string readRequirementsFile(const std::string &path,
                                 package::Requirements &requirements) {
  util::Bytes data;

  if (!util::readRegularFile(path, data))
    return "Product definition plist \"" + path + "\" cannot be read.";

  std::string error;

  switch (package::readRequirements(util::toString(data), requirements,
                                    error)) {
  case package::REQUIREMENTS_NOT_VALID:
    return "Product definition plist \"" + path + "\" is not valid.";
  case package::REQUIREMENTS_BAD_VALUE:
    return error;
  case package::REQUIREMENTS_OK:
    break;
  }

  return std::string();
}

// The highest minimumSystemVersion of the packages, or empty.
std::string getPackageMinimum(const Components &components) {
  std::string minimum;

  for (const auto &component : components) {
    const std::string &version = component->getInfo().minimumSystemVersion;

    if (!version.empty() &&
        (minimum.empty() || package::isLowerVersion(minimum, version)))
      minimum = version;
  }

  return minimum;
}

std::string getName(const Input &input) {
  return util::getBaseName(platform::normalizePath(input.path));
}

// What the Distribution says, from the options and the packages.
std::string makeSettings(const Options &options, const Components &components,
                         package::DistributionSettings &settings,
                         std::ostream &out, std::ostream &err) {
  if (!options.requirements.empty()) {
    const std::string message =
        readRequirementsFile(options.requirements, settings.requirements);

    if (!message.empty())
      return message;
  }

  const std::string minimum = getPackageMinimum(components);

  if (!minimum.empty() && !options.quiet)
    out << "productbuild: Enforcing a mandated minimum OS version of ("
        << minimum
        << ") because a package provided specifies that it requires it.\n";

  settings.os = package::makeOsRanges(settings.requirements, std::string(),
                                      minimum);

  for (const std::string &value : settings.os.ignored)
    warn(err, "Ignoring invalid minimum OS version \"" + value + "\"");

  settings.ui = options.ui;

  for (size_t i = 0; i < components.size(); ++i) {
    const package::PackageInfo &info = components[i]->getInfo();
    package::DistributionPackage entry;
    entry.identifier = info.identifier;
    entry.version = info.version.empty() ? "0" : info.version;
    entry.file = getName(options.packages[i]);
    entry.location = options.packages[i].location;
    // A synthesized Distribution says nothing of the contents.
    entry.hasContents = !options.synthesize;
    entry.installKBytes = info.installKBytes;
    entry.bundles = info.bundles;
    settings.packages.push_back(entry);
  }

  if (!options.synthesize) {
    settings.productId = options.identifier;
    settings.productVersion = options.productVersion;
  }

  return std::string();
}

// The request of the options with what only this program knows.
package::SigningRequest makeSigningRequest(const Options &options,
                                           int64_t time) {
  package::SigningRequest request = options.signing;
  request.identity.passwordVariable = "OSXCROSS_TOOLS_PRODUCTBUILD_PASSWORD";
  request.identity.passwordFileVariable =
      "OSXCROSS_TOOLS_PRODUCTBUILD_PASSWORD_FILE";
  request.timestampVariable = "OSXCROSS_TOOLS_PRODUCTBUILD_TIMESTAMP_URL";
  request.signingTime = time;
  return request;
}

void printSigner(const package::InstallerSigning &signing, std::ostream &out) {
  const std::vector<x509::Certificate> &chain =
      signing.getSigner().identity.chain;
  out << "productbuild: Signing product with identity \""
      << chain.front().commonName << "\" from keychain "
      << signing.getSigner().keychain << "\n";

  for (size_t i = 1; i < chain.size(); ++i)
    out << "productbuild: Adding certificate \"" << chain[i].commonName
        << "\"\n";
}

int writeDistributionFile(const Options &options,
                          const std::string &document, std::ostream &out,
                          std::ostream &err) {
  if (!util::replaceFile(options.output,
                         util::Bytes(document.begin(), document.end())))
    return fail(err, "Cannot write distribution to \"" + options.output +
                         "\". (" + platform::getErrorMessage(errno) + ")");

  if (!options.quiet)
    out << "productbuild: Wrote synthesized distribution to "
        << options.output << "\n";

  return 0;
}

int writeProduct(const Options &options, const std::string &document,
                 const Components &components,
                 const package::InstallerSigning *signing, int64_t time,
                 std::ostream &out, std::ostream &err) {
  const std::string failed =
      "Cannot write product to \"" + options.output + "\". (";
  std::vector<package::ProductComponent> members;
  std::vector<std::pair<uint64_t, uint64_t> > inputs;

  for (size_t i = 0; i < components.size(); ++i) {
    members.push_back(
        {getName(options.packages[i]), components[i].get()});
    uint64_t device = 0, file = 0;

    if (components[i]->getIdentity(device, file))
      inputs.push_back(std::make_pair(device, file));
  }

  archive::XarWriter writer;
  std::string error;

  if (signing != nullptr) {
    if (!writer.sign(signing->getSettings(), error))
      return fail(err, failed + error + ")");

    if (!options.quiet)
      printSigner(*signing, out);
  }

  xml::Element toc = archive::makeXarElement("toc");

  if (!package::addProduct(writer, toc, document, members, error) ||
      !package::writePackage(writer, std::move(toc), time, options.output,
                             inputs, error))
    return fail(err, failed + error + ")");

  if (!options.quiet)
    out << "productbuild: Wrote product to " << options.output << "\n";

  return 0;
}

int build(const Options &options, std::ostream &out, std::ostream &err) {
  if (options.packages.empty())
    return fail(err, "One of --distribution, --package, --component, "
                     "--content or --root is required to specify the product "
                     "contents.");

  std::string message = checkOutput(options.output);

  if (!message.empty())
    return fail(err, message);

  int64_t time;
  std::string error;

  if (!util::getSigningTime(time, error))
    return fail(err, error);

  Components components;
  message = openPackages(options, components);

  if (!message.empty())
    return fail(err, message);

  package::DistributionSettings settings;
  message = makeSettings(options, components, settings, out, err);

  if (!message.empty())
    return fail(err, message);

  std::string document;
  std::vector<std::string> duplicates;

  if (!package::writeDistribution(settings, document, duplicates, error))
    return fail(err, error);

  for (const std::string &identifier : duplicates)
    warn(err, "Two packages have the identifier \"" + identifier + "\".");

  if (options.synthesize)
    return writeDistributionFile(options, document, out, err);

  package::InstallerSigning signing;

  if (options.sign &&
      !signing.prepare(makeSigningRequest(options, time), error))
    return fail(err, error);

  return writeProduct(options, document, components,
                      options.sign ? &signing : nullptr, time, out, err);
}

} // unnamed namespace

int run(const std::vector<std::string> &args, std::ostream &out,
        std::ostream &err) {
  Options options;
  std::string error;
  bool usage;

  if (!parseOptions(args, options, error, usage)) {
    if (!error.empty())
      err << "productbuild: " << error << "\n";

    if (usage)
      err << Usage;

    return 1;
  }

  if (options.version) {
    out << util::formatBuildInfo("productbuild");
    return 0;
  }

  return build(options, out, err);
}

} // namespace program
