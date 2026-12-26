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

#include "common/formats/package/package-search.h"

#include "common/base/platform/platform.h"
#include "common/base/util/text.h"

namespace package {

namespace {

int hexValue(char c) {
  if (c >= '0' && c <= '9')
    return c - '0';

  if (c >= 'a' && c <= 'f')
    return c - 'a' + 10;

  return c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

// "%20" and the like; a '%' without two hex digits stays.
std::string decodePercent(const std::string &text) {
  std::string decoded;

  for (size_t i = 0; i < text.size(); ++i) {
    if (text[i] == '%' && i + 2 < text.size() && hexValue(text[i + 1]) >= 0 &&
        hexValue(text[i + 2]) >= 0) {
      decoded += static_cast<char>(hexValue(text[i + 1]) * 16 +
                                   hexValue(text[i + 2]));
      i += 2;
    } else {
      decoded += text[i];
    }
  }

  return decoded;
}

// The file name that 'url' ends with, or an empty string for a URL that
// names a place elsewhere.
std::string getFileName(const std::string &url) {
  std::string path = util::trimSpace(url);

  if (util::startsWith(path, "file:"))
    path.erase(0, 5);
  else if (util::startsWith(path, "#"))
    path.erase(0, 1);

  path = path.substr(0, path.find('?'));

  if (util::startsWith(path, "/"))
    return std::string();

  const size_t slash = path.rfind('/');
  const std::string name =
      decodePercent(slash == std::string::npos ? path
                                               : path.substr(slash + 1));

  // A separator that was encoded would name another folder.
  return name == "." || name == ".." ||
                 name.find_first_of(std::string("/\\\0", 3)) !=
                     std::string::npos
             ? std::string()
             : name;
}

} // unnamed namespace

bool isBelow(const std::string &path, const std::string &directory) {
  std::string root = platform::normalizePath(
      platform::getRealPath(directory));

  if (!util::endsWith(root, "/"))
    root += '/';

  return util::startsWith(
      platform::normalizePath(platform::getRealPath(path)), root);
}

bool findPackage(const std::string &url,
                 const std::vector<std::string> &directories,
                 std::string &path, std::string &error) {
  const std::string name = getFileName(url);

  if (name.empty()) {
    error = "the package URL \"" + url + "\" does not name a file of a "
            "package folder";
    return false;
  }

  std::vector<std::string> searched = directories;
  searched.push_back(".");

  for (const std::string &directory : searched) {
    const std::string candidate =
        platform::normalizePath(directory) + "/" + name;
    platform::FileInfo info;

    if (!platform::getFileInfo(candidate, true, info))
      continue;

    if (!isBelow(candidate, directory)) {
      error = "\"" + candidate + "\" is a link that leads out of its folder";
      return false;
    }

    path = candidate;
    return true;
  }

  error = "no package found for distribution URL \"" + url + "\"";
  return false;
}

} // namespace package
