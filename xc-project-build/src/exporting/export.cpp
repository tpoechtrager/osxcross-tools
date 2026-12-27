/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/

#include "exporting/export.h"

#include <cerrno>
#include <climits>
#include <cstdlib>
#include <ctime>
#include <iostream>
#include <unistd.h>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/base/util/signing-time.h"
#include "common/base/util/text.h"
#include "exporting/archive.h"
#include "exporting/options.h"
#include "exporting/output.h"
#include "exporting/sign.h"
#include "exporting/tree.h"
#include "signing/profile-store.h"
#include "signing/provider.h"

namespace exporting {

namespace {

const int ArchiveError = 65;
const int OptionsError = 70;

int fail(const std::string &error, int status) {
  std::cerr << "error: " << error << "\n";
  std::cout << "** EXPORT FAILED **\n\n" << std::flush;
  return status;
}

// The resolved path, also of a directory that does not exist yet.
std::string resolvePath(const std::string &path) {
  std::string full = path;

  if (full.empty() || full[0] != '/') {
    char current[PATH_MAX];

    if (getcwd(current, sizeof(current)))
      full = util::joinPath(current, full);
  }

  std::string rest;

  while (!util::pathExists(full) && full.size() > 1) {
    rest = "/" + util::getBaseName(full) + rest;
    full = util::getDirName(full);
  }

  return util::getRealPath(full) + rest;
}

bool isBelow(const std::string &path, const std::string &dir) {
  return path == dir || util::startsWith(path, dir + "/");
}

// Removes the directory of the temporary files at the end.
struct Staging {
  std::string path;

  ~Staging() {
    if (!path.empty())
      util::removeTree(path);
  }

  bool create(const std::string &dir, std::string &error) {
    path = util::joinPath(dir, ".export-XXXXXX");

    if (!mkdtemp(&path[0])) {
      error = "unable to create a directory in " + dir + ": " +
              platform::getErrorMessage(errno);
      path.clear();
      return false;
    }

    return true;
  }
};

bool writePlist(const std::string &dir, const std::string &name,
                const plist::Value &value, std::string &error) {
  const std::string path = util::joinPath(dir, name);

  if (util::writeFile(path, util::toBytes(plist::writeXML(value))))
    return true;

  error = "unable to write " + path;
  return false;
}

// Writes the signed app and the files beside it into 'output'.
bool writeOutput(const Archive &archive, const ExportOptions &options,
                 const SignResult &result, const std::string &work,
                 const std::string &output, std::string &error) {
  std::string name = util::getBaseName(archive.app);
  name.resize(name.size() - 4);
  int64_t time = 0;

  if (!util::getSigningTime(time, error))
    return false;

  const std::string file = name + ".ipa";

  if (!writeZip(util::joinPath(work, "content"), util::joinPath(output, file),
                time, error))
    return false;

  if (options.hasManifest &&
      !writePlist(output, "manifest.plist",
                  makeManifest(options, archive.info, name), error))
    return false;

  return writePlist(output, "DistributionSummary.plist",
                    makeSummary(file, result), error) &&
         writePlist(output, "ExportOptions.plist",
                    makeResolvedOptions(options, result), error);
}

} // unnamed namespace

int runExport(const ExportCommand &command) {
  Archive archive;
  std::string error;

  if (!openArchive(command.archivePath, archive, error))
    return fail(error, ArchiveError);

  util::Bytes data;
  plist::Value plist;

  if (!util::readFile(command.optionsPath, data) ||
      !plist::parse(util::toString(data), plist))
    return fail("Couldn't load -exportOptionsPlist " + command.optionsPath +
                    ": not a readable property list",
                OptionsError);

  ExportOptions options;
  std::vector<std::string> warnings;

  if (!parseExportOptions(plist, archive.info.macOS, options, warnings,
                          error))
    return fail(util::startsWith(error, "Failed to decode")
                    ? "Couldn't load -exportOptionsPlist " + error
                    : "exportArchive " + error,
                OptionsError);

  for (const std::string &warning : warnings)
    std::cerr << "warning: " << warning << "\n";

  if (archive.info.macOS)
    return fail("exportArchive macOS archives cannot be exported yet",
                ArchiveError);

  const std::string target = resolvePath(command.exportPath);
  const std::string source = util::getRealPath(command.archivePath);

  if (isBelow(target, source) || isBelow(source, target))
    return fail("exportArchive the export path and the archive overlap",
                ArchiveError);

  Staging staging;

  if (!util::makeDirectories(target))
    return fail("exportArchive unable to create " + target, ArchiveError);

  if (!staging.create(target, error))
    return fail("exportArchive " + error, ArchiveError);

  const std::string work = util::joinPath(staging.path, "work");
  const std::string content = util::joinPath(work, "content");
  const std::string app = util::joinPath(content + "/Payload",
                                         util::getBaseName(archive.app));
  const std::string output = util::joinPath(staging.path, "output");
  const std::string backup = util::joinPath(staging.path, "backup");

  if (!util::makeDirectories(content + "/Payload") ||
      !util::makeDirectory(output) || !util::makeDirectory(backup))
    return fail("exportArchive unable to create the temporary directories",
                ArchiveError);

  SignRequest request;
  request.archive = archive;
  request.options = options;
  request.app = app;
  request.profilePaths = command.profilePaths;
  request.profileDirs = signing::getDefaultProfileDirectories();
  request.trust = signing::getProfileTrust();
  request.now = static_cast<int64_t>(time(nullptr));
  request.codesign = command.codesign;
  request.work = work;
  request.timestamps = command.timestamps;
  request.keychains = command.keychains;
  SignResult result;

  if (!copyApp(archive.app, app, error) || !signApp(request, result, error))
    return fail("exportArchive " + error, ArchiveError);

  for (const std::string &warning : result.warnings)
    std::cerr << "warning: " << warning << "\n";

  if (!writeOutput(archive, options, result, work, output, error) ||
      !publish(output, target, backup, error))
    return fail("exportArchive " + error, ArchiveError);

  std::cout << "Exported " << archive.scheme << " to: " << target
            << "\n** EXPORT SUCCEEDED **\n\n"
            << std::flush;
  return 0;
}

} // namespace exporting
