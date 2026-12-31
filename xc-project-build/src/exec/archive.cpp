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


#include "build/defaults.h"
#include "exec/archive.h"

#include <cerrno>
#include <cstdio>
#include <ctime>
#include <set>

#include "common/base/macho/file.h"
#include "common/base/macho/macho.h"
#include "common/base/platform/platform.h"
#include "common/base/plist/plist.h"
#include "common/base/util/civil-time.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"

namespace exec {
namespace {

// Copies the content of a directory into an existing one.
bool copyContent(const std::string &from, const std::string &to,
                 std::string &error) {
  std::vector<std::string> names;

  // A build that installed nothing has no DSTROOT.
  if (!util::pathExists(from))
    return true;

  if (!util::listDirectory(from, names)) {
    error = "unable to read '" + from + "'";
    return false;
  }

  for (const std::string &name : names) {
    if (!util::copyTree(util::joinPath(from, name), util::joinPath(to, name),
                        std::vector<std::string>())) {
      error = "unable to copy '" + util::joinPath(from, name) + "': " +
              platform::getErrorMessage(errno);
      return false;
    }
  }

  return true;
}

// The architectures of a program, in the order of its slices.
plist::Value getArchitectures(const std::string &path) {
  plist::Value archs = plist::makeArray();
  util::Bytes data;
  macho::Container container;
  std::string error;

  if (util::readFile(path, data) &&
      macho::parseContainer(data, container, error)) {
    for (const macho::Slice &slice : container.slices)
      archs.append(plist::makeString(
          macho::getArchName(slice.cpuType, slice.cpuSubtype)));
  }

  return archs;
}

// ApplicationProperties of an archive of one app; a NONE value otherwise.
plist::Value getApplication(const std::vector<Target> &targets,
                            const std::string &products) {
  std::vector<std::string> top, apps;
  const std::string applications = util::joinPath(products, "Applications");

  if (!util::listDirectory(products, top) || top.size() != 1 ||
      top[0] != "Applications" || !util::listDirectory(applications, apps) ||
      apps.size() != 1 || !util::endsWith(apps[0], ".app"))
    return plist::Value();

  const std::string app = util::joinPath(applications, apps[0]);
  // A macOS app has Contents/, those of the other platforms do not.
  const bool deep = util::isDirectory(util::joinPath(app, "Contents"));
  util::Bytes data;
  plist::Value info;

  if (!util::readFile(util::joinPath(app, deep ? "Contents/Info.plist"
                                               : "Info.plist"),
                      data) ||
      !plist::parse(util::toString(data), info))
    return plist::Value();

  plist::Value value = plist::makeDict();
  value.set("ApplicationPath", plist::makeString("Applications/" + apps[0]));
  value.set("Architectures",
            getArchitectures(util::joinPath(
                app, (deep ? "Contents/MacOS/" : "") +
                         info["CFBundleExecutable"].string)));

  for (const char *key : {"CFBundleIdentifier", "CFBundleShortVersionString",
                          "CFBundleVersion"}) {
    if (info[key].isString())
      value.set(key, info[key]);
  }

  std::string identity, team;

  for (const Target &target : targets) {
    if (target.table.get("WRAPPER_NAME") != apps[0])
      continue;

    identity = target.table.get("CODE_SIGN_IDENTITY");
    team = target.table.get("DEVELOPMENT_TEAM");
  }

  // Empty for an ad-hoc signature.
  value.set("SigningIdentity",
            plist::makeString(identity == "-" ? "" : identity));
  value.set("Team", plist::makeString(team));
  return value;
}

std::string getCreationDate() {
  const util::CivilTime now = util::toCivilTime(time(nullptr));
  char text[32];
  snprintf(text, sizeof(text), "%04d-%02d-%02dT%02d:%02d:%02dZ",
           static_cast<int>(now.year), now.month, now.day, now.hour,
           now.minute, now.second);
  return text;
}

bool isReplaceable(const std::string &path) {
  std::vector<std::string> names;

  if (util::isSymlink(path) || !util::isDirectory(path))
    return false;

  if (util::listDirectory(path, names) && names.empty())
    return true;

  util::Bytes data;
  plist::Value info;
  return util::readRegularFile(util::joinPath(path, "Info.plist"), data) &&
         plist::parse(util::toString(data), info) &&
         info["ArchiveVersion"].type == plist::Value::INTEGER;
}

} // unnamed namespace

bool writeArchive(const std::vector<Target> &targets, const std::string &scheme,
                  std::string path, std::string &error) {
  if (targets.empty())
    return true;

  if (!util::endsWith(path, ".xcarchive"))
    path += ".xcarchive";

  if (util::pathExists(path) || util::isSymlink(path)) {
    if (!isReplaceable(path)) {
      error = "'" + path + "' exists and is not an archive";
      return false;
    }

    if (!util::removeTree(path)) {
      error = "unable to remove '" + path + "'";
      return false;
    }
  }

  const std::string products = util::joinPath(path, "Products");
  const std::string dsyms = util::joinPath(path, "dSYMs");

  if (!util::makeDirectories(products) || !util::makeDirectories(dsyms)) {
    error = "unable to create '" + path +
            "': " + platform::getErrorMessage(errno);
    return false;
  }

  if (!copyContent(targets.back().table.get("DSTROOT"), products, error))
    return false;

  std::set<std::string> copied;

  for (const Target &target : targets) {
    const std::string name = target.table.get("DWARF_DSYM_FILE_NAME");
    const std::string dsym =
        util::joinPath(target.table.get("DWARF_DSYM_FOLDER_PATH"), name);

    if (name.empty() || !util::isDirectory(dsym) ||
        !copied.insert(name).second)
      continue;

    if (!util::copyTree(dsym, util::joinPath(dsyms, name),
                        std::vector<std::string>())) {
      error = "unable to copy '" + dsym + "'";
      return false;
    }
  }

  // The App Store needs the programs of Apple's that watch apps of watchOS 2
  // and iMessage apps have.
  for (const Target &target : targets) {
    const build::ProductExtras *extras =
        build::getProductExtras(target.table.get("PRODUCT_TYPE"));

    if (!extras || !extras->archiveFolder)
      continue;

    const std::string folder =
        extras->stubFolder
            ? util::joinPath(
                  util::joinPath(target.table.get("TARGET_BUILD_DIR"),
                                 target.table.get("WRAPPER_NAME")),
                  extras->stubFolder)
            : util::joinPath(target.table.get("TARGET_TEMP_DIR"),
                             extras->archiveFolder);
    const std::string copy = util::joinPath(path, extras->archiveFolder);

    if (util::isDirectory(folder) &&
        !util::copyTree(folder, copy, std::vector<std::string>())) {
      error = "unable to copy '" + folder + "'";
      return false;
    }
  }

  plist::Value info = plist::makeDict();
  const plist::Value application = getApplication(targets, products);

  if (application.isDict())
    info.set("ApplicationProperties", application);

  plist::Value date;
  date.type = plist::Value::DATE;
  date.string = getCreationDate();
  info.set("ArchiveVersion", plist::makeInteger(2));
  info.set("CreationDate", date);
  info.set("Name", plist::makeString(scheme));
  info.set("SchemeName", plist::makeString(scheme));

  if (!util::writeFile(util::joinPath(path, "Info.plist"),
                       util::toBytes(plist::writeXML(info)))) {
    error = "unable to write the Info.plist of '" + path + "'";
    return false;
  }

  return true;
}

} // namespace exec
