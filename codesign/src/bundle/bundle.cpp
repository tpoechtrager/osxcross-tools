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

#include <cerrno>

#include "common/base/platform/platform.h"
#include "common/base/util/bytes.h"
#include "common/base/util/file.h"
#include "common/base/macho/macho.h"

namespace bundle {

namespace {

// A thin Mach-O file, or a fat file whose first architecture is one.
bool isMachO(const util::Bytes &data) {
  if (data.size() < 8)
    return false;

  bool is64, bigEndian;

  if (macho::readThinMagic(data.data(), data.size(), is64, bigEndian))
    return true;

  const uint32_t fatMagic = util::readBE32(data.data());

  if ((fatMagic != 0xcafebabe && fatMagic != 0xcafebabf) ||
      data.size() < 24 || util::readBE32(data.data() + 4) == 0)
    return false;

  // The offset of the first fat_arch, 64 bits wide in a fat_arch_64.
  const uint64_t offset =
      fatMagic == 0xcafebabe
          ? util::readBE32(data.data() + 16)
          : uint64_t(util::readBE32(data.data() + 16)) << 32 |
                util::readBE32(data.data() + 20);

  if (offset == 0 || offset > data.size() - 4)
    return false;

  return macho::readThinMagic(data.data() + offset, data.size() - offset,
                              is64, bigEndian);
}

} // namespace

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

  // Apple's codesign goes by the directories, not by the extension:
  // Contents/ first, then the version directory.
  const std::string versionDir = util::joinPath(
      path, "Versions/" + (version.empty() ? std::string("Current") : version));

  if (util::isDirectory(util::joinPath(path, "Contents"))) {
    result.contentDir = util::joinPath(path, "Contents");
    result.infoPlistPath = util::joinPath(result.contentDir, "Info.plist");
  } else if (util::isDirectory(versionDir)) {
    result.versioned = true;
    result.contentDir = versionDir;
    result.infoPlistPath =
        util::joinPath(result.contentDir, "Resources/Info.plist");
  } else if (!version.empty()) {
    error = "bundle format unrecognized, invalid, or unsuitable";
    return false;
  } else {
    result.contentDir = path;
    result.shallow = true;
    result.infoPlistPath = util::joinPath(path, "Info.plist");

    if (!util::isRegularFile(result.infoPlistPath) &&
        util::isRegularFile(util::joinPath(path, "Resources/Info.plist")))
      result.infoPlistPath = util::joinPath(path, "Resources/Info.plist");
  }

  const bool hasInfo =
      util::readFile(result.infoPlistPath, result.infoPlistData);

  if (hasInfo && (!plist::parse(util::toString(result.infoPlistData),
                                result.infoPlist) ||
                  !result.infoPlist.isDict())) {
    error = "bundle format unrecognized, invalid, or unsuitable";
    return false;
  }

  platform::FileInfo info;

  if (!hasInfo && (result.versioned ||
                   platform::getFileInfo(result.infoPlistPath, false, info) ||
                   errno != ENOENT)) {
    error = "bundle format unrecognized, invalid, or unsuitable";
    return false;
  }

  const plist::Value &executable = result.infoPlist["CFBundleExecutable"];

  if (executable.isString() && !executable.string.empty()) {
    const std::string dir =
        result.shallow || result.versioned
            ? result.contentDir
            : util::joinPath(result.contentDir, "MacOS");
    result.executablePath = util::joinPath(dir, executable.string);

    // Apple's codesign on macOS 26 takes a bundle whose executable is
    // missing as a bundle without one.
    if (!util::isRegularFile(result.executablePath))
      result.executablePath.clear();
  }

  if (result.executablePath.empty() && !result.versioned &&
      (!executable.isString() || executable.string.empty())) {
    std::string name = util::getBaseName(path);
    const size_t dot = name.rfind('.');
    if (dot != std::string::npos)
      name.resize(dot);
    const std::string directory =
        result.shallow ? result.contentDir
                       : util::joinPath(result.contentDir, "MacOS");
    const std::string candidate = util::joinPath(directory, name);
    if (util::isRegularFile(candidate))
      result.executablePath = candidate;
  }

  if (!hasInfo && result.executablePath.empty()) {
    error = "bundle format unrecognized, invalid, or unsuitable";
    return false;
  }

  if (result.executablePath.empty()) {
    result.detached = true;
    result.detachedCode = result.infoPlistData;
  } else {
    // Apple's codesign on macOS 26 signs any other file, a thin or fat
    // static archive or text, like a bundle without a main executable,
    // with the file as the code ("bundle with generic").
    util::Bytes data;

    if (!util::readFile(result.executablePath, data)) {
      error = result.executablePath + ": cannot read the file";
      return false;
    }

    if (!isMachO(data)) {
      if (!hasInfo) {
        error = "bundle format unrecognized, invalid, or unsuitable";
        return false;
      }
      result.detached = true;
      result.detachedCode.swap(data);
    }
  }

  bundle = result;
  return true;
}

} // namespace bundle
