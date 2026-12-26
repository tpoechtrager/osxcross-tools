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

#include <cerrno>

#include "common/base/platform/platform.h"
#include "common/base/util/build-info.h"
#include "common/base/util/regex.h"
#include "common/base/util/signing-time.h"
#include "common/formats/archive/xar-writer.h"
#include "common/formats/package/component-package.h"
#include "common/formats/package/output.h"
#include "common/formats/package/scripts.h"
#include "common/formats/package/signing.h"
#include "program/compression.h"
#include "program/identity.h"
#include "program/messages.h"
#include "program/options.h"
#include "program/payload-source.h"

namespace program {

namespace {

// The value of generator-version in PackageInfo.
const char *const Generator = "osxcross-tools pkgbuild";

typedef std::vector<std::pair<uint64_t, uint64_t> > Files;

std::string getDirectory(const std::string &path) {
  const size_t slash = path.find_last_of("/\\");

  if (slash == std::string::npos)
    return ".";

  return slash == 0 ? path.substr(0, 1) : path.substr(0, slash);
}

bool isSameFile(const platform::FileInfo &a, const platform::FileInfo &b) {
  return a.device == b.device && a.file == b.file;
}

// Whether 'directory' is 'root' or somewhere below it.
bool isInside(std::string directory, const platform::FileInfo &root) {
  platform::FileInfo info;

  if (!platform::getFileInfo(directory, true, info))
    return false;

  while (!isSameFile(info, root)) {
    directory += "/..";
    platform::FileInfo above;

    if (!platform::getFileInfo(directory, true, above) ||
        isSameFile(above, info))
      return false;

    info = above;
  }

  return true;
}

// The message of an output that cannot be used, or empty.
std::string checkOutput(const std::string &output) {
  const std::string directory = getDirectory(output);
  platform::FileInfo info;

  if (!platform::getFileInfo(directory, true, info) ||
      info.type != platform::FILE_DIRECTORY)
    return "directory \"" + directory + "\" does not exist for writing \"" +
           output.substr(output.find_last_of("/\\") + 1) + "\".";

  if (!platform::getFileInfo(output, false, info))
    return std::string();

  if (info.type == platform::FILE_DIRECTORY)
    return "output path \"" + output +
           "\" is a directory; specify a path to the package to be written.";

  if (info.type == platform::FILE_SYMLINK)
    return "output path \"" + output + "\" is a symbolic link.";

  return std::string();
}

// The message of a folder that cannot be packed, or empty.
std::string checkFolder(const std::string &what, const std::string &path,
                        const std::string &output) {
#ifdef _WIN32
  return "packing a folder (" + what + ") does not work on Windows, which "
         "has no executable bit.";
#endif
  platform::FileInfo info;
  const std::string name = what + " path \"" + path + "\"";

  if (!platform::getFileInfo(path, true, info))
    return "Specified " + name + " does not exist.";

  if (info.type != platform::FILE_DIRECTORY)
    return "Specified " + name + " is not a directory.";

  if (isInside(getDirectory(output), info))
    return "the package cannot be written into the packed " + what +
           " folder.";

  return std::string();
}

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

// The message of components that cannot be packed, or empty. Those that do
// not exist are reported when they are located.
std::string checkComponents(const std::vector<std::string> &components,
                            const std::string &output) {
  for (const std::string &component : components) {
#ifdef _WIN32
    return "packing a folder (component) does not work on Windows, which has "
           "no executable bit.";
#endif
    platform::FileInfo info;

    if (platform::getFileInfo(component, true, info) &&
        info.type == platform::FILE_DIRECTORY &&
        isInside(getDirectory(output), info))
      return "the package cannot be written into a packed component.";
  }

  return std::string();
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

package::SigningRequest makeSigningRequest(const Options &options,
                                           int64_t time) {
  package::SigningRequest request;
  request.identity.name = options.identity;
  request.identity.keychains = options.keychains;
  request.identity.certificates = options.certificates;
  request.identity.passwordVariable = "OSXCROSS_TOOLS_PKGBUILD_PASSWORD";
  request.identity.passwordFileVariable =
      "OSXCROSS_TOOLS_PKGBUILD_PASSWORD_FILE";
  request.timestamp = options.timestamp;
  request.timestampURL = options.timestampURL;
  request.timestampVariable = "OSXCROSS_TOOLS_PKGBUILD_TIMESTAMP_URL";
  request.signingTime = time;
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

int build(const Options &options, std::ostream &out, std::ostream &err) {
  const std::string failed =
      "Cannot write package to \"" + options.output + "\". (";

  std::string message = checkContents(options);

  if (message.empty() && options.hasPackageVersion &&
      options.packageVersion.empty())
    message = "the version is empty.";

  if (message.empty())
    message = checkOutput(options.output);

  const std::string root = options.noPayload ? std::string() : options.root;

  if (message.empty() && !root.empty())
    message = checkFolder("root", root, options.output);

  if (message.empty() && !options.noPayload)
    message = checkComponents(options.components, options.output);

  if (message.empty() && !options.scripts.empty())
    message = checkFolder("scripts", options.scripts, options.output);

  if (!message.empty())
    return fail(err, message);

  int64_t time;
  std::string error, value;

  if (!util::getSigningTime(time, error))
    return fail(err, error);

  package::TreeRules rules;
  rules.accept = package::acceptPayloadEntry;

  if (!compileFilters(options, rules, error))
    return fail(err, error);

  if (options.analyze)
    return analyzeRoot(options, rules, out, err, error) ? 0 : fail(err, error);

  PayloadSource source;
  package::Tree scripts;
  package::ComponentSettings settings;
  settings.info.generatorVersion = Generator;
  settings.payloadSettings.ownership = options.ownership;
  settings.payloadSettings.userId = platform::getUserId();

  if (platform::getEnvironment("SOURCE_DATE_EPOCH", value) && !value.empty())
    settings.payloadSettings.maxTime = time;

  if (!applyCompression(options, settings, err))
    return CompressionExitCode;

  package::InstallerSigning signing;

  // Before the folder is read, which may take long.
  if (options.sign &&
      !signing.prepare(makeSigningRequest(options, time), error))
    return fail(err, error);

  package::PackageInfo prior;

  if (!options.prior.empty() &&
      !package::readComponentPackageInfo(options.prior, prior, error))
    return fail(err, "Could not load prior package at \"" + options.prior +
                         "\".");

  if (!root.empty()) {
    if (!readRoot(options, rules, source, settings.info, out, err, error))
      return fail(err, error);

    settings.payload = &source.tree;
  } else if (!options.noPayload) {
    if (!readComponents(options, rules, source, settings.info, out, err,
                        error))
      return fail(err, error);

    settings.payload = &source.tree;
    settings.info.hasInstallLocation = true;
    settings.info.installLocation = source.installLocation;
  }

  message = setIdentity(options, source,
                        options.prior.empty() ? nullptr : &prior,
                        settings.info, out);

  if (!message.empty())
    return fail(err, message);

  if (!options.scripts.empty()) {
    package::TreeRules scriptRules;
    scriptRules.accept = package::acceptScriptsEntry;
    std::string refusal;

    if (!package::collectTree(options.scripts, scriptRules, scripts, refusal,
                              error))
      return fail(err, failed + (refusal.empty() ? error : refusal) + ")");

    printWarnings(scripts, err);
    settings.scripts = &scripts;
  }

  // Outlives the temporary files of the component.
  platform::SignalBlock block;
  package::ComponentPackage component;

  if (!component.prepare(settings, getDirectory(options.output), block,
                         error))
    return fail(err, failed + error + ")");

  if (!options.quiet) {
    printTopLevelScripts(component.getInfo().preinstall, out);
    printTopLevelScripts(component.getInfo().postinstall, out);
  }

  archive::XarWriter writer;

  if (options.sign) {
    if (!writer.sign(signing.getSettings(), error))
      return fail(err, failed + error + ")");

    if (!options.quiet)
      printSigner(signing, out);
  }

  xml::Element toc = archive::makeXarElement("toc");
  uint64_t id = 1;
  component.addTo(writer, toc, id);
  xml::Element xar = archive::makeXarElement("xar");
  xar.children.push_back(std::move(toc));

  if (!writer.prepare(std::move(xar), archive::formatXarTime(time), error))
    return fail(err, failed + error + ")");

  package::PackageOutput output(options.output, Files());

  if (!writer.write(output, error) || !output.commit(error)) {
    if (!output.getError().empty())
      error = output.getError();

    return fail(err, failed + error + ")");
  }

  if (!options.quiet)
    out << "pkgbuild: Wrote package to " << options.output << "\n";

  return 0;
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
