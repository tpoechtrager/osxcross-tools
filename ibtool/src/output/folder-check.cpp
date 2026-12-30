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
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#include "output/folder-check.h"

#include <vector>

#include "common/base/plist/plist.h"
#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"

namespace output {

namespace {

const size_t MaxInfoSize = 1024 * 1024;

bool hasStoryboardInfo(const std::string &path) {
  util::Bytes data;
  plist::Value info;
  return util::readRegularFile(util::joinPath(path, "Info.plist"), data,
                               MaxInfoSize, false) &&
         plist::parse(util::toString(data), info) &&
         (info["NSStoryboardVersion"].type == plist::Value::INTEGER ||
          info["UIStoryboardVersion"].type == plist::Value::INTEGER);
}

// Whether all in the folder is what ibtool writes; 'inner' for a folder
// *.nib.
bool hasOnlyProducts(const std::string &path, bool inner) {
  std::vector<std::string> names;
  if (!util::listDirectory(path, names))
    return false;
  for (const std::string &name : names) {
    const std::string entry = util::joinPath(path, name);
    platform::FileInfo info;
    if (!platform::getFileInfo(entry, false, info))
      return false;
    const bool nib = util::endsWith(name, ".nib");
    if (info.type == platform::FILE_REGULAR) {
      if (!nib && (inner || (name != "Info.plist" &&
                             name != "StringsFiles.plist")))
        return false;
    } else if (info.type != platform::FILE_DIRECTORY || inner || !nib ||
               !hasOnlyProducts(entry, true)) {
      return false;
    }
  }
  return true;
}

bool isEmpty(const std::string &path) {
  std::vector<std::string> names;
  return util::listDirectory(path, names) && names.empty();
}

bool isFolder(const std::string &path) {
  platform::FileInfo info;
  return platform::getFileInfo(path, false, info) &&
         info.type == platform::FILE_DIRECTORY;
}

} // unnamed namespace

bool isCompiledStoryboard(const std::string &path, std::string &error) {
  if (isFolder(path) && hasOnlyProducts(path, false) &&
      hasStoryboardInfo(path))
    return true;
  error = "'" + path + "' is not a compiled storyboard";
  return false;
}

bool isCompiledFolder(const std::string &path, std::string &error) {
  if (isFolder(path) && isEmpty(path))
    return true;
  if (util::endsWith(path, ".storyboardc"))
    return isCompiledStoryboard(path, error);
  // The folder of a XIB that has a NIB for each of several systems.
  if (isFolder(path) && util::endsWith(path, ".nib") &&
      hasOnlyProducts(path, true))
    return true;
  error = "'" + path + "' is not a compiled storyboard or NIB";
  return false;
}

} // namespace output
