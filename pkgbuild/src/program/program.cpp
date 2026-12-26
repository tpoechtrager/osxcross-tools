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
#include "program/options.h"

namespace program {

namespace {

// The value of generator-version in PackageInfo.
const char *const Generator = "osxcross-tools pkgbuild";

typedef std::vector<std::pair<uint64_t, uint64_t> > Files;

int fail(std::ostream &err, const std::string &message) {
  err << "pkgbuild: error: " << message << "\n";
  return 1;
}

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

bool collect(const std::string &folder, package::TreeRules &rules,
             package::Tree &tree, std::ostream &err, std::string &error) {
  std::string refusal;

  if (!package::collectTree(folder, rules, tree, refusal, error)) {
    if (!refusal.empty())
      error = refusal;

    return false;
  }

  for (const std::string &warning : tree.warnings)
    err << "pkgbuild: warning: " << warning << "\n";

  return true;
}

int build(const Options &options, std::ostream &out, std::ostream &err) {
  const std::string failed =
      "Cannot write package to \"" + options.output + "\". (";

  if (!options.noPayload && options.root.empty())
    return fail(err, "One of --root or --component is required to specify "
                     "package contents.");

  if (!options.hasIdentifier)
    return fail(err, "No package identifier specified and not exactly one "
                     "component to derive it from.");

  if (options.identifier.empty())
    return fail(err, "the identifier is empty.");

  if (options.hasPackageVersion && options.packageVersion.empty())
    return fail(err, "the version is empty.");

  std::string message = checkOutput(options.output);
  const std::string root = options.noPayload ? std::string() : options.root;

  if (message.empty() && !root.empty())
    message = checkFolder("root", root, options.output);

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
  const std::vector<std::string> filters =
      options.filters.empty()
          ? std::vector<std::string>(1, package::DefaultTreeFilter)
          : options.filters;
  rules.filters.resize(filters.size());

  for (size_t i = 0; i < filters.size(); ++i)
    if (!rules.filters[i].compile(filters[i]))
      return fail(err, "bad --filter expression \"" + filters[i] + "\".");

  package::Tree payload, scripts;
  package::ComponentSettings settings;
  settings.info.identifier = options.identifier;
  settings.info.version =
      options.hasPackageVersion ? options.packageVersion : "0";
  settings.info.hasInstallLocation = options.hasInstallLocation;
  settings.info.installLocation = options.installLocation;
  settings.info.generatorVersion = Generator;
  settings.payloadSettings.ownership = options.ownership;
  settings.payloadSettings.userId = platform::getUserId();

  if (platform::getEnvironment("SOURCE_DATE_EPOCH", value) && !value.empty())
    settings.payloadSettings.maxTime = time;

  if (!root.empty()) {
    if (!collect(root, rules, payload, err, error))
      return fail(err, failed + error + ")");

    settings.payload = &payload;
  }

  if (!options.scripts.empty()) {
    package::TreeRules scriptRules;
    scriptRules.accept = package::acceptScriptsEntry;

    if (!collect(options.scripts, scriptRules, scripts, err, error))
      return fail(err, failed + error + ")");

    settings.scripts = &scripts;
  }

  // Outlives the temporary files of the component.
  platform::SignalBlock block;
  package::ComponentPackage component;

  if (!component.prepare(settings, getDirectory(options.output), block,
                         error))
    return fail(err, failed + error + ")");

  if (!options.quiet) {
    for (const package::PackageScript &script : component.getInfo().preinstall)
      out << "pkgbuild: Adding top-level " << script.file.substr(2)
          << " script\n";

    for (const package::PackageScript &script :
         component.getInfo().postinstall)
      out << "pkgbuild: Adding top-level " << script.file.substr(2)
          << " script\n";
  }

  archive::XarWriter writer;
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
