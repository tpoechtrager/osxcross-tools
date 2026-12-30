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

#include "output/link.h"

#include "common/base/plist/load.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "output/folder-check.h"
#include "output/names.h"
#include "output/strings.h"

namespace output {

namespace {

const size_t MaxFileSize = 64 * 1024 * 1024;

bool readInput(const std::string &path, bool followLinks, Linked &linked,
               util::Bytes &data, std::string &error) {
  if (!util::readRegularFile(path, data, MaxFileSize, followLinks)) {
    error = "cannot read '" + path + "'";
    return false;
  }
  linked.inputs.push_back(path);
  return true;
}

// The files of 'folder' of the storyboard at 'path', which has been checked.
bool readFolder(const std::string &path, const std::string &folder,
                util::Publisher::Folder &copy, Linked &linked,
                std::string &error) {
  const std::string directory =
      folder.empty() ? path : util::joinPath(path, folder);
  std::vector<std::string> names;
  if (!util::listDirectory(directory, names)) {
    error = "cannot read '" + directory + "'";
    return false;
  }
  for (const std::string &name : names) {
    const std::string relative =
        folder.empty() ? name : util::joinPath(folder, name);
    if (relative == "StringsFiles.plist")
      continue;
    const std::string entry = util::joinPath(path, relative);
    if (folder.empty() && util::isDirectory(entry)) {
      if (!readFolder(path, relative, copy, linked, error))
        return false;
      continue;
    }
    util::Publisher::File file{relative, {}};
    if (!readInput(entry, false, linked, file.data, error))
      return false;
    copy.files.push_back(file);
  }
  return true;
}

// The strings files that the compile step noted. They can be anywhere, so
// only files that are strings files are copied.
bool readStrings(const std::string &path, const std::string &directory,
                 Linked &linked, std::string &error) {
  const std::string list = util::joinPath(path, "StringsFiles.plist");
  if (!util::pathExists(list))
    return true;
  util::Bytes data;
  std::vector<StringsFile> files;
  if (!readInput(list, false, linked, data, error))
    return false;
  if (!readStringsList(util::toString(data), files)) {
    error = "'" + list + "' is damaged";
    return false;
  }

  for (const StringsFile &file : files) {
    const bool dictionary = util::endsWith(file.path, ".stringsdict");
    plist::Loaded loaded;
    util::Bytes content;
    if (!dictionary && !util::endsWith(file.path, ".strings")) {
      error = "'" + file.path + "' is not a strings file";
      return false;
    }
    if (!readInput(file.path, true, linked, content, error))
      return false;
    if (!plist::load(util::toString(content), false, loaded) ||
        !loaded.value.isDict()) {
      error = "'" + file.path + "' is not a strings file";
      return false;
    }
    linked.files.push_back(util::Publisher::File{
        util::joinPath(util::joinPath(directory, file.language + ".lproj"),
                       getStem(path) +
                           (dictionary ? ".stringsdict" : ".strings")),
        content});
  }
  return true;
}

} // unnamed namespace

bool addLinked(const std::string &path, const std::string &directory,
               Linked &linked, std::string &error) {
  if (!util::endsWith(path, ".storyboardc")) {
    error = "'" + path + "' is not a compiled storyboard";
    return false;
  }
  if (!isCompiledStoryboard(path, error))
    return false;

  std::string destination = directory;
  const std::string parent = util::getBaseName(util::getDirName(path));
  if (util::endsWith(parent, ".lproj") && isFileName(parent))
    destination = util::joinPath(destination, parent);

  util::Publisher::Folder folder{
      util::joinPath(destination, util::getBaseName(path)), {}};
  if (!readFolder(path, std::string(), folder, linked, error))
    return false;
  linked.folders.push_back(folder);
  return readStrings(path, directory, linked, error);
}

} // namespace output
