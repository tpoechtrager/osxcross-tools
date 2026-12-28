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
 *  exception for OpenSSL; see pkgbuild/COPYING.                       *
 ***********************************************************************/

#include "program/program.h"

#include "common/base/platform/platform.h"
#include "common/base/util/build-info.h"
#include "common/base/util/file.h"
#include "common/base/util/regex.h"
#include "common/base/util/signing-time.h"
#include "common/formats/archive/xar-writer.h"
#include "common/formats/package/component-import.h"
#include "common/formats/package/component-package.h"
#include "common/formats/package/output.h"
#include "common/formats/package/paths.h"
#include "common/formats/package/scripts.h"
#include "common/formats/package/signing.h"
#include "common/tls/tls.h"
#include "program/compression.h"
#include "program/identity.h"
#include "program/messages.h"
#include "program/options.h"
#include "program/payload-source.h"

namespace program {

namespace {

// The value of generator-version in PackageInfo.
const char *const Generator = "osxcross-tools pkgbuild";

// What the options ask for that does not go together, or empty.
std::string checkContents(const Options &options) {
  const bool hasRoot = !options.root.empty();
  const bool hasComponents = !options.components.empty();

  if (options.analyze)
    return hasRoot && !hasComponents && options.componentPropertyList.empty()
               ? std::string()
               : "--analyze takes a --root folder and no component options.";

  if (hasRoot && hasComponents)
    return "--root and --component cannot be used together.";

  if (!options.componentPropertyList.empty() && !hasRoot)
    return "--component-plist can be used only when a --root is specified.";

  if (!options.noPayload && !hasRoot && !hasComponents)
    return "One of --root or --component is required to specify package "
           "contents.";

  return std::string();
}

// The message of an output that cannot be used, or empty.
std::string checkOutput(const std::string &output) {
  switch (package::checkOutputPath(output)) {
  case package::OUTPUT_WITHOUT_DIRECTORY:
    return "directory \"" + package::getOutputDirectory(output) +
           "\" does not exist for writing \"" + util::getBaseName(output) +
           "\".";
  case package::OUTPUT_IS_DIRECTORY:
    return "output path \"" + output +
           "\" is a directory; specify a path to the package to be written.";
  case package::OUTPUT_IS_SYMLINK:
    return "output path \"" + output + "\" is a symbolic link.";
  case package::OUTPUT_USABLE:
    break;
  }

  return std::string();
}

// The message of a folder that cannot be packed, or empty.
std::string checkFolder(const std::string &what, const std::string &path,
                        const std::string &output) {
  const std::string name = what + " path \"" + path + "\"";

  switch (package::checkPackedFolder(path, output)) {
  case package::FOLDER_UNSUPPORTED:
    return "packing a folder (" + what + ") does not work on Windows, which "
           "has no executable bit.";
  case package::FOLDER_MISSING:
    return "Specified " + name + " does not exist.";
  case package::FOLDER_NOT_DIRECTORY:
    return "Specified " + name + " is not a directory.";
  case package::FOLDER_HOLDS_OUTPUT:
    return "the package cannot be written into the packed " + what +
           " folder.";
  case package::FOLDER_USABLE:
    break;
  }

  return std::string();
}

// The message of components that cannot be packed, or empty. Those that are
// missing or no directories are reported when they are located.
std::string checkComponents(const std::vector<std::string> &components,
                            const std::string &output) {
  for (const std::string &component : components) {
    const package::FolderCheck check =
        package::checkPackedFolder(component, output);

    if (check == package::FOLDER_UNSUPPORTED)
      return checkFolder("component", component, output);

    if (check == package::FOLDER_HOLDS_OUTPUT)
      return "the package cannot be written into a packed component.";
  }

  return std::string();
}

// What is wrong with the options and the paths they name, or empty.
std::string checkOptions(const Options &options) {
  std::string message = checkContents(options);

  if (message.empty() && options.hasPackageVersion &&
      options.packageVersion.empty())
    message = "the version is empty.";

  if (message.empty())
    message = checkOutput(options.output);

  if (message.empty() && !options.noPayload && !options.root.empty())
    message = checkFolder("root", options.root, options.output);

  if (message.empty() && !options.noPayload)
    message = checkComponents(options.components, options.output);

  if (message.empty() && !options.scripts.empty())
    message = checkFolder("scripts", options.scripts, options.output);

  return message;
}

bool compileFilters(const Options &options, package::TreeRules &rules,
                    std::string &error) {
  const std::vector<std::string> filters =
      options.filters.empty()
          ? std::vector<std::string>(1, package::DefaultTreeFilter)
          : options.filters;
  rules.filters.resize(filters.size());

  for (size_t i = 0; i < filters.size(); ++i) {
    if (!rules.filters[i].compile(filters[i])) {
      error = "bad --filter expression \"" + filters[i] + "\".";
      return false;
    }
  }

  return true;
}

void printTopLevelScripts(const std::vector<package::PackageScript> &scripts,
                          std::ostream &out) {
  for (const package::PackageScript &script : scripts)
    if (script.componentId.empty())
      out << "pkgbuild: Adding top-level " << script.file.substr(2)
          << " script\n";
}

// The request of the options with what only this program knows.
package::SigningRequest makeSigningRequest(const Options &options,
                                           int64_t time) {
  package::SigningRequest request = options.signing;
  request.identity.passwordVariable = "OSXCROSS_TOOLS_PKGBUILD_PASSWORD";
  request.identity.passwordFileVariable =
      "OSXCROSS_TOOLS_PKGBUILD_PASSWORD_FILE";
  request.timestampVariable = "OSXCROSS_TOOLS_PKGBUILD_TIMESTAMP_URL";
  request.signingTime = time;
  request.connector = &tls::getConnector();
  return request;
}

void printSigner(const package::InstallerSigning &signing, std::ostream &out) {
  const std::vector<x509::Certificate> &chain =
      signing.getSigner().identity.chain;
  out << "pkgbuild: Signing package with identity \""
      << chain.front().commonName << "\" from keychain "
      << signing.getSigner().keychain << "\n";

  for (size_t i = 1; i < chain.size(); ++i)
    out << "pkgbuild: Adding certificate \"" << chain[i].commonName << "\"\n";
}

// What the package is made of. 'settings' points into the other two.
struct Contents {
  PayloadSource source;
  package::Tree scripts;
  package::ComponentSettings settings;
};

// Reads the folders and settles the identity of the package. Returns the
// message of a failure, or empty.
std::string collectContents(const Options &options,
                            const package::TreeRules &rules,
                            const package::PackageInfo *prior,
                            Contents &contents, std::ostream &out,
                            std::ostream &err) {
  package::ComponentSettings &settings = contents.settings;
  PayloadSource &source = contents.source;
  std::string error;

  if (!options.noPayload) {
    const bool read =
        options.root.empty()
            ? readComponents(options, rules, source, settings.info, out, err,
                             error)
            : readRoot(options, rules, source, settings.info, out, err, error);

    if (!read)
      return error;

    settings.payload = &source.tree;

    if (options.root.empty()) {
      settings.info.hasInstallLocation = true;
      settings.info.installLocation = source.installLocation;
    }
  }

  const std::string message =
      setIdentity(options, source, prior, settings.info, out);

  if (!message.empty() || options.scripts.empty())
    return message;

  package::TreeRules scriptRules;
  scriptRules.accept = package::acceptScriptsEntry;
  scriptRules.secrets = rules.secrets;
  std::string refusal;

  if (!package::collectTree(options.scripts, scriptRules, contents.scripts,
                            refusal, error))
    return "Cannot write package to \"" + options.output + "\". (" +
           (refusal.empty() ? error : refusal) + ")";

  printWarnings(contents.scripts, err);
  settings.scripts = &contents.scripts;
  return std::string();
}

// Makes the members of the component package and writes it. 'signing' is null
// for an unsigned package.
int writeComponentPackage(const Options &options,
                          const package::ComponentSettings &settings,
                          const package::InstallerSigning *signing,
                          const package::FileList &inputs, int64_t time,
                          std::ostream &out, std::ostream &err) {
  const std::string failed =
      "Cannot write package to \"" + options.output + "\". (";
  std::string error;

  // Outlives the temporary files of the component.
  platform::SignalBlock block;
  package::ComponentPackage component;

  if (!component.prepare(settings,
                         package::getOutputDirectory(options.output), block,
                         error))
    return fail(err, failed + error + ")");

  if (!options.quiet) {
    printTopLevelScripts(component.getInfo().preinstall, out);
    printTopLevelScripts(component.getInfo().postinstall, out);
  }

  archive::XarWriter writer;

  if (signing != nullptr) {
    if (!writer.sign(signing->getSettings(), error))
      return fail(err, failed + error + ")");

    if (!options.quiet)
      printSigner(*signing, out);
  }

  xml::Element toc = archive::makeXarElement("toc");
  uint64_t id = 1;
  component.addTo(writer, toc, id);

  if (!package::writePackage(writer, std::move(toc), time, options.output,
                             inputs, error))
    return fail(err, failed + error + ")");

  if (!options.quiet)
    out << "pkgbuild: Wrote package to " << options.output << "\n";

  return 0;
}

int build(const Options &options, std::ostream &out, std::ostream &err) {
  const std::string message = checkOptions(options);

  if (!message.empty())
    return fail(err, message);

  int64_t time;
  std::string error;

  if (!util::getSigningTime(time, error))
    return fail(err, error);

  package::TreeRules rules;
  rules.accept = package::acceptPayloadEntry;

  if (!compileFilters(options, rules, error))
    return fail(err, error);

  if (!checkLargePayload(options, err))
    return CompressionExitCode;

  if (options.analyze)
    return analyzeRoot(options, rules, out, err, error) ? 0 : fail(err, error);

  Contents contents;
  package::ComponentSettings &settings = contents.settings;
  settings.info.generatorVersion = Generator;
  settings.payloadSettings =
      package::makePayloadSettings(options.ownership, time);
  settings.payloadSettings.largePayload = options.largePayload;

  if (!applyCompression(options, settings, err))
    return CompressionExitCode;

  package::InstallerSigning signing;

  // Before the folder is read, which may take long.
  if (options.sign &&
      !signing.prepare(makeSigningRequest(options, time), error))
    return fail(err, error);

  rules.secrets = signing.getInputs();
  // The files that are read, which the output must not replace.
  package::FileList inputs = signing.getInputs();

  for (const std::string &path : {options.prior, options.componentPropertyList})
    if (!path.empty())
      package::addFile(path, inputs);

  package::PackageInfo prior;

  if (!options.prior.empty() &&
      !package::readComponentPackageInfo(options.prior, prior, error))
    return fail(err, "Could not load prior package at \"" + options.prior +
                         "\".");

  const std::string refused = collectContents(
      options, rules, options.prior.empty() ? nullptr : &prior, contents, out,
      err);

  if (!refused.empty())
    return fail(err, refused);

  return writeComponentPackage(options, settings,
                               options.sign ? &signing : nullptr, inputs, time,
                               out, err);
}

} // unnamed namespace

int run(const std::vector<std::string> &args, std::ostream &out,
        std::ostream &err) {
  Options options;
  std::string error;
  bool usage;

  if (!parseOptions(args, options, error, usage)) {
    if (!error.empty())
      err << "pkgbuild: " << error << "\n";

    if (usage)
      err << Usage;

    return 1;
  }

  if (options.version) {
    out << util::formatBuildInfo("pkgbuild");
    return 0;
  }

  return build(options, out, err);
}

} // namespace program
