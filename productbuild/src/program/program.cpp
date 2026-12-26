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

#include "common/base/platform/platform.h"
#include "common/base/util/build-info.h"
#include "common/base/util/file.h"
#include "common/base/util/signing-time.h"
#include "common/formats/archive/xar-writer.h"
#include "common/formats/package/distribution.h"
#include "common/formats/package/output.h"
#include "common/formats/package/paths.h"
#include "common/formats/package/product-archive.h"
#include "common/formats/package/requirements.h"
#include "common/formats/package/signing.h"
#include "program/contents.h"
#include "program/messages.h"
#include "program/options.h"

namespace program {

namespace {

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

// What the Distribution says, from the options and the packages.
std::string makeSettings(const Options &options, const Contents &contents,
                         package::DistributionSettings &settings,
                         std::ostream &out, std::ostream &err) {
  if (!options.requirements.empty()) {
    const std::string message =
        readRequirementsFile(options.requirements, settings.requirements);

    if (!message.empty())
      return message;
  }

  const std::string minimum = contents.getPackageMinimum();

  if (!minimum.empty() && !options.quiet)
    out << "productbuild: Enforcing a mandated minimum OS version of ("
        << minimum
        << ") because a package provided specifies that it requires it.\n";

  settings.os = package::makeOsRanges(
      settings.requirements, contents.getComponentMinimum(), minimum);

  for (const std::string &value : settings.os.ignored)
    warn(err, "Ignoring invalid minimum OS version \"" + value + "\"");

  settings.ui = options.ui;
  contents.describe(options, settings);
  return std::string();
}

void printOsVersions(const package::OsRanges &os, std::ostream &out) {
  if (os.ranges.empty())
    return;

  out << "productbuild: Supported OS versions:";

  for (const package::OsRange &range : os.ranges)
    out << " [Min: " << range.min << ", Before: "
        << (range.before.empty() ? "None" : range.before) << "]";

  out << "\n";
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
                 const Contents &contents,
                 const package::InstallerSigning *signing, int64_t time,
                 std::ostream &out, std::ostream &err) {
  const std::string failed =
      "Cannot write product to \"" + options.output + "\". (";
  archive::XarWriter writer;
  std::string error;

  if (signing != nullptr) {
    if (!writer.sign(signing->getSettings(), error))
      return fail(err, failed + error + ")");

    if (!options.quiet)
      printSigner(*signing, out);
  }

  xml::Element toc = archive::makeXarElement("toc");

  if (!package::addProduct(writer, toc, document, contents.getMembers(),
                           package::ProductFiles(), error) ||
      !package::writePackage(writer, std::move(toc), time, options.output,
                             contents.getIdentities(), error))
    return fail(err, failed + error + ")");

  if (!options.quiet)
    out << "productbuild: Wrote product to " << options.output << "\n";

  return 0;
}

// --component-compression: empty, or what is wrong with it.
std::string checkCompression(const std::string &value) {
  if (value.empty() || value == "default" || value == "legacy" ||
      value == "auto")
    return std::string();

  if (value == "none")
    return "--component-compression none is not supported yet.";

  return "--component-compression takes default, legacy, auto or none.";
}

int build(const Options &options, std::ostream &out, std::ostream &err) {
  if (options.inputs.empty())
    return fail(err, "One of --distribution, --package, --component, "
                     "--content or --root is required to specify the product "
                     "contents.");

  std::string message = checkOutput(options.output);

  if (message.empty())
    message = checkCompression(options.componentCompression);

  if (!message.empty())
    return fail(err, message);

  int64_t time;
  std::string error;

  if (!util::getSigningTime(time, error))
    return fail(err, error);

  // Outlives the temporary files of the components.
  platform::SignalBlock block;
  Contents contents;
  message = contents.read(options, out);

  // Before the components are compressed, which may take long.
  package::InstallerSigning signing;

  if (message.empty() && options.sign && !options.synthesize &&
      !signing.prepare(makeSigningRequest(options, time), error))
    message = error;

  if (message.empty() && !options.synthesize)
    message = contents.pack(
        options, time, package::getOutputDirectory(options.output), block);

  package::DistributionSettings settings;

  if (message.empty())
    message = makeSettings(options, contents, settings, out, err);

  if (!message.empty())
    return fail(err, message);

  std::string document;
  std::vector<std::string> duplicates;

  if (!package::writeDistribution(settings, document, duplicates, error))
    return fail(err, error);

  for (const std::string &identifier : duplicates)
    warn(err, "multiple packages with identifier \"" + identifier + "\"");

  if (options.synthesize)
    return writeDistributionFile(options, document, out, err);

  const int status = writeProduct(options, document, contents,
                                  options.sign ? &signing : nullptr, time,
                                  out, err);

  if (status == 0 && !options.quiet)
    printOsVersions(settings.os, out);

  return status;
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
