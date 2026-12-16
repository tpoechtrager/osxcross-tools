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

#include "common/platform/windows-path.h"

namespace platform {
namespace windows {

namespace {

bool isSeparator(char c) { return c == '/' || c == '\\'; }

bool isLetter(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool hasPrefix(const std::string &text, const char *prefix) {
  return text.compare(0, std::string(prefix).size(), prefix) == 0;
}

} // unnamed namespace

std::string normalizePath(const std::string &path) {
  std::string result = path;

  for (char &c : result) {
    if (c == '\\')
      c = '/';
  }

  // "\\?\C:\x" and "\\?\UNC\srv\share" are the long forms of "C:\x" and
  // "\\srv\share".
  if (hasPrefix(result, "//?/UNC/"))
    return "//" + result.substr(8);

  if (hasPrefix(result, "//?/") && result.size() >= 6 &&
      isLetter(result[4]) && result[5] == ':')
    return result.substr(4);

  return result;
}

size_t getRootLength(const std::string &path) {
  if (path.size() >= 3 && isLetter(path[0]) && path[1] == ':' &&
      isSeparator(path[2]))
    return 3;

  if (path.size() >= 3 && isSeparator(path[0]) && isSeparator(path[1]) &&
      !isSeparator(path[2])) {
    // "//server/share/": the root includes the separator after the share.
    // Without a share or without the last separator, all of it is the root.
    const size_t server = path.find_first_of("/\\", 2);

    if (server == std::string::npos)
      return path.size();

    const size_t share = path.find_first_of("/\\", server + 1);
    return share == std::string::npos ? path.size() : share + 1;
  }

  return !path.empty() && isSeparator(path[0]) ? 1 : 0;
}

bool isAbsolutePath(const std::string &path) {
  return getRootLength(path) != 0;
}

} // namespace windows
} // namespace platform
