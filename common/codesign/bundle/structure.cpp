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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#include "common/codesign/bundle/structure.h"

#include <cerrno>
#include <vector>

#include "common/codesign/bundle/detached.h"
#include "common/base/platform/platform.h"
#include "common/base/util/file.h"

namespace bundle {

namespace {

struct Item {
  std::string name;
  platform::FileInfo info; // of a symbolic link itself
  std::string target;      // of a symbolic link

  bool isDirectory() const { return info.type == platform::FILE_DIRECTORY; }
  bool isSymlink() const { return info.type == platform::FILE_SYMLINK; }

  bool isPlainFile() const {
    return info.type == platform::FILE_REGULAR && !(info.mode & 0111);
  }
};

bool readDirectory(const std::string &path, std::vector<Item> &items,
                   std::string &error) {
  std::vector<std::string> names;

  if (!util::listDirectory(path, names)) {
    error = path + ": cannot read the directory";
    return false;
  }

  for (const std::string &name : names) {
    const std::string itemPath = util::joinPath(path, name);
    Item item;
    item.name = name;

    if (!platform::getFileInfo(itemPath, /*followLinks=*/false, item.info) ||
        (item.isSymlink() && !util::readLink(itemPath, item.target))) {
      error = itemPath + ": cannot read the file";
      return false;
    }

    items.push_back(item);
  }

  return true;
}

std::string skipDotSlash(const std::string &path) {
  return path.compare(0, 2, "./") ? path : path.substr(2);
}

bool checkAppRoot(const std::vector<Item> &items) {
  for (const Item &item : items) {
    const bool allowed = item.name == ".LSOverride" ||
                         item.name == ".DS_Store" || item.name == "Icon\r" ||
                         item.name == ".SoftwareDepot.tracking";

    if (!(item.name == "Contents" && item.isDirectory()) &&
        !(allowed && item.isPlainFile()))
      return false;
  }

  return true;
}

// 'current' receives the target of Versions/Current.
bool checkVersions(const std::vector<Item> &items, std::string &current) {
  bool hasVersion = false;

  for (const Item &item : items) {
    if (item.isDirectory()) {
      hasVersion = true;
    } else if (item.name == "Current" && item.isSymlink()) {
      current = item.target;
      const std::string version = skipDotSlash(current);

      if (version.empty() || version == "." || version == ".." ||
          version.find('/') != std::string::npos)
        return false;
    } else if (item.name != ".DS_Store" || !item.isPlainFile()) {
      return false;
    }
  }

  return hasVersion && !current.empty();
}

bool checkFrameworkRoot(const std::vector<Item> &items,
                        const std::string &current) {
  for (const Item &item : items) {
    if (item.isSymlink()) {
      const std::string target = skipDotSlash(item.target);

      if (target != "Versions/Current/" + item.name &&
          target != "Versions/" + current + "/" + item.name)
        return false;
    } else if (!(item.name == "Versions" && item.isDirectory()) &&
               !((item.name == ".DS_Store" || item.name == "module.map") &&
                 item.isPlainFile())) {
      return false;
    }
  }

  return true;
}

bool isRegularFile(const std::string &path) {
  return util::isRegularFile(path) && !util::isSymlink(path);
}

// Whether the root directory shows another file than the one at 'path' in
// the current version.
bool isOtherFile(const Bundle &bundle, const std::string &path) {
  if (path.empty())
    return false;

  const std::string shown = util::joinPath(
      bundle.root, path.substr(bundle.contentDir.size() + 1));
  platform::FileInfo info;
  return platform::getFileInfo(shown, /*followLinks=*/true, info) &&
         util::getRealPath(shown) != util::getRealPath(path);
}

} // unnamed namespace

bool checkRoot(const Bundle &bundle, verify::Status &status,
               std::string &error) {
  status = verify::VALID;

  if (bundle.shallow)
    return true;

  std::vector<Item> items, versions;

  if (!readDirectory(bundle.root, items, error))
    return false;

  if (!bundle.versioned) {
    if (!checkAppRoot(items))
      status = verify::UNSEALED_ROOT;

    return true;
  }

  std::string current;

  if (!readDirectory(util::joinPath(bundle.root, "Versions"), versions,
                     error))
    return false;

  if (!checkVersions(versions, current) || !checkFrameworkRoot(items, current))
    status = verify::UNSEALED_FRAMEWORK_ROOT;

  return true;
}

bool checkSignatureDirectory(const Bundle &bundle, verify::Status &status,
                             std::string &error) {
  status = verify::VALID;
  const std::string path = util::joinPath(bundle.contentDir, "_CodeSignature");
  std::vector<Item> items;

  platform::FileInfo info;

  // The signature may be in another file (-D).
  if (!platform::getFileInfo(path, /*followLinks=*/false, info) &&
      errno == ENOENT)
    return true;

  if (!readDirectory(path, items, error))
    return false;

  for (const Item &item : items) {
    const bool isEmpty =
        item.name == "CodeSignature" && item.info.size == 0;

    if (item.info.type != platform::FILE_REGULAR ||
        (item.name != "CodeResources" && !isEmpty &&
         !(bundle.detached && isDetachedFile(item.name))))
      status = verify::UNSEALED_ROOT;
  }

  return true;
}

bool checkSignatureFiles(const Bundle &bundle, verify::Status &status,
                         std::string &error) {
  status = verify::VALID;
  const std::string path = util::joinPath(bundle.contentDir, "_CodeSignature");
  std::vector<Item> items;

  if (!util::isDirectory(path))
    return true;

  if (!readDirectory(path, items, error))
    return false;

  for (const Item &item : items) {
    if (item.info.type != platform::FILE_REGULAR)
      status = verify::UNSEALED_ROOT;
  }

  return true;
}

bool checkStructure(const Bundle &bundle, bool quick, verify::Status &status,
                    std::string &error) {
  status = verify::VALID;

  if (!quick && !checkSignatureDirectory(bundle, status, error))
    return false;

  if (status != verify::VALID)
    return true;

  const std::string &code = bundle.executablePath.empty()
                                ? bundle.infoPlistPath
                                : bundle.executablePath;

  // An Info.plist that does not exist is not bound.
  if (!isRegularFile(code) || (util::pathExists(bundle.infoPlistPath) &&
                               !isRegularFile(bundle.infoPlistPath))) {
    status = verify::NOT_REGULAR_FILE;
    return true;
  }

  // Not for a version that was selected by name.
  if (bundle.versioned && util::getBaseName(bundle.contentDir) == "Current" &&
      (isOtherFile(bundle, bundle.executablePath) ||
       isOtherFile(bundle, bundle.infoPlistPath))) {
    status = verify::AMBIGUOUS_BUNDLE;
    return true;
  }

  return checkRoot(bundle, status, error);
}

bool hasOwnContents(const Bundle &bundle) {
  const std::string root = util::getRealPath(bundle.root);
  const std::string content = util::getRealPath(bundle.contentDir);
  return content == root ||
         content.compare(0, root.size() + 1, root + "/") == 0;
}

} // namespace bundle
