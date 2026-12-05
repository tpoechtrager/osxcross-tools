/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#include "bundle/bundle.h"

#include "util/file.h"

namespace bundle {

std::string Bundle::getIdentifier() const {
  const plist::Value &identifier = infoPlist["CFBundleIdentifier"];
  return identifier.isString() ? identifier.string : std::string();
}

std::string Bundle::getCodeResourcesPath() const {
  return util::joinPath(contentDir, "_CodeSignature/CodeResources");
}

bool hasBundleExtension(const std::string &name) {
  static const char *const Extensions[] = {
      ".app",    ".framework", ".appex",   ".xpc",
      ".bundle", ".plugin",    ".kext",    ".systemextension",
      ".dext",   ".qlgenerator", ".mdimporter", ".prefPane",
      ".saver",  ".service",   ".wdgt",    ".ideplugin"};

  for (const char *extension : Extensions) {
    const std::string text = extension;

    if (name.size() > text.size() &&
        !name.compare(name.size() - text.size(), text.size(), text))
      return true;
  }

  return false;
}

bool openBundle(const std::string &path, const std::string &version,
                Bundle &bundle, std::string &error) {
  Bundle result;
  result.root = path;
  const std::string name = util::getBaseName(path);
  result.framework = name.size() > 10 &&
                     !name.compare(name.size() - 10, 10, ".framework");

  const std::string versions = util::joinPath(path, "Versions");

  if (result.framework && util::isDirectory(versions)) {
    result.contentDir = util::joinPath(
        versions, version.empty() ? std::string("Current") : version);

    if (!util::isDirectory(result.contentDir)) {
      error = "bundle format unrecognized, invalid, or unsuitable";
      return false;
    }

    result.infoPlistPath =
        util::joinPath(result.contentDir, "Resources/Info.plist");
  } else if (util::isDirectory(util::joinPath(path, "Contents"))) {
    result.contentDir = util::joinPath(path, "Contents");
    result.infoPlistPath = util::joinPath(result.contentDir, "Info.plist");
  } else {
    result.contentDir = path;
    result.shallow = true;
    result.infoPlistPath = util::joinPath(path, "Info.plist");

    if (result.framework &&
        !util::isRegularFile(result.infoPlistPath) &&
        util::isRegularFile(util::joinPath(path, "Resources/Info.plist")))
      result.infoPlistPath = util::joinPath(path, "Resources/Info.plist");
  }

  if (!util::readFile(result.infoPlistPath, result.infoPlistData) ||
      !plist::parse(util::toString(result.infoPlistData),
                    result.infoPlist) ||
      !result.infoPlist.isDict()) {
    error = "bundle format unrecognized, invalid, or unsuitable";
    return false;
  }

  const plist::Value &executable = result.infoPlist["CFBundleExecutable"];

  if (executable.isString() && !executable.string.empty()) {
    const std::string dir =
        result.shallow || result.framework
            ? result.contentDir
            : util::joinPath(result.contentDir, "MacOS");
    result.executablePath = util::joinPath(dir, executable.string);

    if (!util::isRegularFile(result.executablePath)) {
      error = "main executable failed strict validation";
      return false;
    }
  }

  bundle = result;
  return true;
}

} // namespace bundle
