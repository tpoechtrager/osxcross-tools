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

#include "common/formats/package/resources.h"

#include <cerrno>
#include <map>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "common/formats/package/package-search.h"

namespace package {

namespace {

const std::string Suffix = ".lproj";

const std::pair<const char *, const char *> LanguageNames[] = {
    {"English", "en"}, {"French", "fr"},  {"German", "de"},
    {"Japanese", "ja"}, {"Dutch", "nl"},  {"Italian", "it"},
    {"Spanish", "es"},  {"Base", "base"}, {"zh_CN", "zh-Hans"},
    {"zh_TW", "zh-Hant"}};

typedef std::map<std::string, std::string> Files; // name to path

// Adds the file at 'path' as 'name'; 'directory' is the resource folder.
bool addFile(const std::string &directory, const std::string &name,
             const std::string &path, Files &files, std::string &error) {
  if (!isBelow(path, directory)) {
    error = "the resource \"" + path + "\" is a link that leads out of \"" +
            directory + "\"";
    return false;
  }

  const auto added = files.insert(std::make_pair(name, path));

  if (!added.second && added.first->second != path) {
    error = "\"" + added.first->second + "\" and \"" + path +
            "\" would both be the resource " + name;
    return false;
  }

  return true;
}

// What is at 'path', following links; 'found' is false if nothing is. False
// if the system does not say.
bool examine(const std::string &path, platform::FileInfo &info, bool &found,
             std::string &error) {
  found = platform::getFileInfo(path, true, info);

  if (found || errno == ENOENT || errno == ENOTDIR)
    return true;

  error = "cannot examine the resource \"" + path +
          "\": " + platform::getErrorMessage(errno);
  return false;
}

// The regular file at 'path'. A directory is an error.
bool findFile(const std::string &path, bool &found, std::string &error) {
  platform::FileInfo info;

  if (!examine(path, info, found, error))
    return false;

  if (found && info.type != platform::FILE_REGULAR) {
    error = "the resource \"" + path + "\" is not a file";
    return false;
  }

  return true;
}

bool isInside(const std::string &reference) {
  if (reference.empty() || platform::isAbsolutePath(reference))
    return false;

  for (size_t start = 0; start <= reference.size();) {
    size_t end = reference.find('/', start);

    if (end == std::string::npos)
      end = reference.size();

    if (reference.compare(start, end - start, "..") == 0)
      return false;

    start = end + 1;
  }

  return true;
}

} // unnamed namespace

std::string getLanguageFolderName(const std::string &name) {
  if (!util::endsWith(name, Suffix))
    return name;

  std::string language = name.substr(0, name.size() - Suffix.size());

  for (const auto &entry : LanguageNames) {
    if (language == entry.first)
      return entry.second + Suffix;
  }

  // "en_GB", "es_419"
  const size_t underscore = language.find('_');

  if (underscore != std::string::npos)
    language[underscore] = '-';

  return language + Suffix;
}

bool findResources(const std::string &directory,
                   std::vector<std::string> &references,
                   std::vector<Resource> &resources, std::string &error) {
  std::vector<platform::DirectoryEntry> entries;

  if (!platform::listDirectory(directory, entries)) {
    error = "cannot read the resource folder \"" + directory + "\"";
    return false;
  }

  const std::string top = platform::normalizePath(directory);
  std::vector<std::string> languages; // the .lproj folders on disk
  Files files;

  for (const platform::DirectoryEntry &entry : entries) {
    platform::FileInfo info;
    bool there = false;

    if (!util::endsWith(entry.name, Suffix))
      continue;

    if (!examine(top + "/" + entry.name, info, there, error))
      return false;

    if (!there || info.type != platform::FILE_DIRECTORY)
      continue;

    languages.push_back(entry.name);
    const std::string strings =
        top + "/" + entry.name + "/Localizable.strings";
    bool found;

    if (!findFile(strings, found, error))
      return false;

    if (found &&
        !addFile(top,
                 getLanguageFolderName(entry.name) + "/Localizable.strings",
                 strings, files, error))
      return false;
  }

  for (std::string &reference : references) {
    if (!isInside(reference)) {
      error = "the resource \"" + reference +
              "\" is not a path within the resource folder";
      return false;
    }

    const std::string name = util::getBaseName(reference);
    bool found, anywhere = false;

    if (!findFile(top + "/" + reference, found, error) ||
        (found && !addFile(top, name, top + "/" + reference, files, error)))
      return false;

    anywhere = found;

    for (const std::string &language : languages) {
      const std::string path = top + "/" + language + "/" + reference;

      if (!findFile(path, found, error) ||
          (found && !addFile(top, getLanguageFolderName(language) + "/" + name,
                             path, files, error)))
        return false;

      anywhere = anywhere || found;
    }

    if (!anywhere) {
      error = "the resource \"" + reference + "\" does not exist in \"" +
              directory + "\"";
      return false;
    }

    reference = name;
  }

  resources.clear();

  for (const auto &file : files) {
    platform::FileInfo info;

    if (!platform::getFileInfo(file.second, true, info)) {
      error = "cannot examine the resource \"" + file.second +
              "\": " + platform::getErrorMessage(errno);
      return false;
    }

    resources.push_back({file.first, file.second, info.device, info.file});
  }

  return true;
}

} // namespace package
