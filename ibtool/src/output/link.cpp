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

#include <utility>

#include "common/base/plist/load.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "output/folder-check.h"
#include "output/names.h"
#include "output/strings.h"

namespace output {

namespace {

const size_t MaxFileSize = 64 * 1024 * 1024;
const size_t MaxListSize = 1024 * 1024; // of StringsFiles.plist

bool readInput(const std::string &path, bool followLinks, Linked &linked,
               util::Bytes &data, std::string &error) {
  if (!util::readRegularFile(path, data, MaxFileSize, followLinks)) {
    error = "cannot read '" + path + "'";
    return false;
  }
  linked.inputs.push_back(path);
  if (!linked.budget.take(data.size())) {
    error = "the output is too large";
    return false;
  }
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
    copy.files.push_back(std::move(file));
  }
  return true;
}

// A strings file that the compile step noted, and its place in the app.
struct Translation {
  std::string source, destination;
};

// Reads StringsFiles.plist. All sources and destinations are noted in
// 'linked' before any of them is read.
bool listStrings(const std::string &path, const std::string &directory,
                 Linked &linked, std::vector<Translation> &translations,
                 std::string &error) {
  const std::string list = util::joinPath(path, "StringsFiles.plist");
  if (!util::pathExists(list))
    return true;
  util::Bytes data;
  std::vector<StringsFile> files;
  if (!util::readRegularFile(list, data, MaxListSize, false)) {
    error = "cannot read '" + list + "'";
    return false;
  }
  linked.inputs.push_back(list);
  if (!readStringsList(util::toString(data), files)) {
    error = "'" + list + "' is damaged";
    return false;
  }

  for (const StringsFile &file : files) {
    const bool dictionary = util::endsWith(file.path, ".stringsdict");
    if (!dictionary && !util::endsWith(file.path, ".strings")) {
      error = "'" + file.path + "' is not a strings file";
      return false;
    }
    const std::string destination = util::joinPath(
        util::joinPath(directory, file.language + ".lproj"),
        getStem(path) + (dictionary ? ".stringsdict" : ".strings"));
    translations.push_back(Translation{file.path, destination});
    linked.inputs.push_back(file.path);
    linked.products.push_back(destination);
  }
  return true;
}

// The strings files can be anywhere, so only files that are strings files are
// copied.
bool readStrings(const std::vector<Translation> &translations, Linked &linked,
                 std::string &error) {
  for (const Translation &translation : translations) {
    util::Publisher::File file{translation.destination, {}};
    if (!readInput(translation.source, true, linked, file.data, error))
      return false;
    plist::Loaded loaded;
    if (!plist::load(util::toString(file.data), false, loaded) ||
        !loaded.value.isDict()) {
      error = "'" + translation.source + "' is not a strings file";
      return false;
    }
    linked.files.push_back(std::move(file));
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
  linked.protectedFolders.push_back(path);
  linked.products.push_back(folder.path);
  std::vector<Translation> translations;
  if (!listStrings(path, directory, linked, translations, error) ||
      !readFolder(path, std::string(), folder, linked, error))
    return false;
  linked.folders.push_back(std::move(folder));
  return readStrings(translations, linked, error);
}

} // namespace output
