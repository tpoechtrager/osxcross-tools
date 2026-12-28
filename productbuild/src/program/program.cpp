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
#include "common/formats/package/scripts.h"
#include "common/formats/package/signing.h"
#include "common/tls/tls.h"
#include "program/contents.h"
#include "program/messages.h"
#include "program/options.h"
#include "program/supplied.h"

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

  const std::string provided = contents.getProvidedMinimum();

  // The minimum of --large-payload was announced with the contents.
  if (!provided.empty() && !options.quiet)
    out << "productbuild: Enforcing a mandated minimum OS version of ("
        << provided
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
  request.connector = &tls::getConnector();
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
                          const std::string &document,
                          const package::FileList &inputs, std::ostream &out,
                          std::ostream &err) {
  // Outlives the temporary file of the output.
  platform::SignalBlock block;
  package::PackageOutput output(options.output, inputs);
  std::string error;

  if (!output.write(reinterpret_cast<const uint8_t *>(document.data()),
                    document.size()) ||
      !output.commit(error))
    return fail(err, "Cannot write distribution to \"" + options.output +
                         "\". (" +
                         (output.getError().empty() ? error
                                                    : output.getError()) +
                         ")");

  if (!options.quiet)
    out << "productbuild: Wrote synthesized distribution to "
        << options.output << "\n";

  return 0;
}

// What goes into a product archive besides the signature.
struct Product {
  std::string document;
  std::vector<package::ProductComponent> members;
  package::FileList inputs; // the files read
  package::ProductFiles files;
};

int writeProduct(const Options &options, const Product &product,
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

  if (!package::addProduct(writer, toc, product.document, product.members,
                           product.files, error) ||
      !package::writePackage(writer, std::move(toc), time, options.output,
                             product.inputs, error))
    return fail(err, failed + error + ")");

  if (!options.quiet)
    out << "productbuild: Wrote product to " << options.output << "\n";

  return 0;
}

// The Scripts archive of --scripts. Returns the message of a failure, or
// empty.
std::string readScripts(const Options &options,
                        const package::FileList &secrets, int64_t time,
                        std::vector<uint8_t> &packed, std::ostream &err) {
  const std::string name = "Specified scripts path \"" + options.scripts +
                           "\"";

  switch (package::checkPackedFolder(options.scripts, options.output)) {
  case package::FOLDER_UNSUPPORTED:
    return "packing a folder (scripts) does not work on Windows, which has no "
           "executable bit.";
  case package::FOLDER_MISSING:
    return name + " does not exist.";
  case package::FOLDER_NOT_DIRECTORY:
    return name + " is not a directory.";
  case package::FOLDER_HOLDS_OUTPUT:
    return "the product cannot be written into the packed scripts folder.";
  case package::FOLDER_USABLE:
    break;
  }

  package::TreeRules rules;
  rules.accept = package::acceptScriptsEntry;
  rules.secrets = secrets;
  package::Tree tree;
  std::string refusal, error;
  const int64_t maxTime =
      package::makePayloadSettings(package::OWNERSHIP_RECOMMENDED, time)
          .maxTime;

  if (!package::collectTree(options.scripts, rules, tree, refusal, error) ||
      !package::packScripts(tree, 0, packed, error, maxTime))
    return "Cannot add the scripts. (" +
           (refusal.empty() ? error : refusal) + ")";

  for (const std::string &warning : tree.warnings)
    warn(err, warning);

  return std::string();
}

// The options that do not go together, or empty.
std::string checkSources(const Options &options) {
  if (options.distribution.empty()) {
    if (options.synthesize && options.largePayload)
      return "--synthesize cannot be used with --large-payload.\n"
             "              The existing payload format used by the provided "
             "package(s) will be used.";

    return options.inputs.empty()
               ? "One of --distribution, --package, --component, --content "
                 "or --root is required to specify the product contents."
               : std::string();
  }

  if (!options.inputs.empty())
    return "--distribution cannot be used with --package, --component, "
           "--content or --root; use --package-path to locate packages "
           "referenced by the given distribution.";

  if (options.synthesize)
    return "--synthesize cannot be used with --distribution.";

  if (options.largePayload)
    return "--distribution cannot be used with --large-payload.\n"
           "              The existing payload format used by the packages "
           "referenced in the distribution will be used.";

  return std::string();
}

// --component-compression: empty, or what is wrong with it.
std::string checkCompression(const std::string &value) {
  if (value.empty() || value == "default" || value == "legacy" ||
      value == "auto" || value == "none")
    return std::string();

  return "--component-compression takes default, legacy, auto or none.";
}

// The Distribution of the options and packages, which 'settings' also
// describes. Returns the message of a failure, or empty.
std::string writeNewDistribution(const Options &options,
                                 const Contents &contents,
                                 package::DistributionSettings &settings,
                                 std::string &document, std::ostream &out,
                                 std::ostream &err) {
  const std::string message =
      makeSettings(options, contents, settings, out, err);

  if (!message.empty())
    return message;

  std::vector<std::string> duplicates;
  std::string error;

  if (!package::writeDistribution(settings, document, duplicates, error))
    return error;

  for (const std::string &identifier : duplicates)
    warn(err, "multiple packages with identifier \"" + identifier + "\"");

  return std::string();
}

int build(const Options &options, std::ostream &out, std::ostream &err) {
  std::string message = checkSources(options);

  if (message.empty())
    message = checkOutput(options.output);

  if (message.empty())
    message = checkCompression(options.componentCompression);

  if (!message.empty())
    return fail(err, message);

  int64_t time;
  std::string error;

  if (!util::getSigningTime(time, error))
    return fail(err, error);

  package::InstallerSigning signing;

  // First: what the folders must not hold is then known, and the signals are
  // not yet held back while a password is asked for.
  if (options.sign && !options.synthesize &&
      !signing.prepare(makeSigningRequest(options, time), error))
    return fail(err, error);

  const package::FileList &secrets = signing.getInputs();
  // Outlives the temporary files of the components.
  platform::SignalBlock block;
  // The two sources of a product; the members point into the one used.
  Contents contents;
  SuppliedProduct supplied;
  const bool fromFile = !options.distribution.empty();
  Product product;
  message = fromFile ? supplied.read(options, secrets, err)
                     : contents.read(options, secrets, out, err);

  if (message.empty() && !options.scripts.empty() && !options.synthesize)
    message =
        readScripts(options, secrets, time, product.files.scripts, err);

  if (message.empty() && !options.synthesize)
    message = contents.pack(
        options, time, package::getOutputDirectory(options.output), block);

  package::DistributionSettings settings;

  if (message.empty() && !fromFile)
    message = writeNewDistribution(options, contents, settings,
                                   product.document, out, err);

  if (!message.empty())
    return fail(err, message);

  // The files that are read, which the output must not replace.
  package::FileList inputs =
      fromFile ? supplied.getIdentities() : contents.getIdentities();
  inputs.insert(inputs.end(), secrets.begin(), secrets.end());

  for (const std::string &path : {options.requirements, options.distribution})
    if (!path.empty())
      package::addFile(path, inputs);

  if (options.synthesize)
    return writeDistributionFile(options, product.document, inputs, out, err);

  if (fromFile) {
    product.document = supplied.getDocument();
    product.members = supplied.getMembers();
    product.files.resources = supplied.getResources();
  } else {
    product.members = contents.getMembers();
  }

  product.inputs = inputs;
  const int status =
      writeProduct(options, product, options.sign ? &signing : nullptr, time,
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
