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

#include "common/formats/extract/names.h"

namespace unpack {

bool splitName(const std::string &name, std::vector<std::string> &components,
               std::string &error) {
  components.clear();

  if (name.find('\0') != std::string::npos) {
    error = "the name has a NUL character";
    return false;
  }

  if (!name.empty() && name[0] == '/') {
    error = "the name is an absolute path";
    return false;
  }

  size_t start = 0;

  while (name.compare(start, 2, "./") == 0) {
    start += 2;

    while (start < name.size() && name[start] == '/')
      start++;
  }

  size_t end = name.size();

  if (end > start && name[end - 1] == '/')
    end--;

  if (name.compare(start, end - start, ".") == 0 || start == end)
    return true;

  size_t at = start;

  while (at <= end) {
    size_t slash = name.find('/', at);

    if (slash == std::string::npos || slash > end)
      slash = end;

    const std::string part = name.substr(at, slash - at);

    if (part.empty()) {
      error = "the name has an empty component";
      return false;
    }

    if (part == "." || part == "..") {
      error = "the name has a '" + part + "' component";
      return false;
    }

    if (part.size() > MaxComponentSize) {
      error = "the name has a component of more than 255 bytes";
      return false;
    }

    components.push_back(part);
    at = slash + 1;
  }

  return true;
}

std::string joinName(const std::vector<std::string> &components,
                     size_t count) {
  std::string text;

  for (size_t i = 0; i < count && i < components.size(); i++) {
    if (i != 0)
      text += '/';

    text += components[i];
  }

  return text;
}

bool isSelectedBy(const std::string &selection, const std::string &path) {
  if (selection.empty() || selection == path)
    return true;

  return path.size() > selection.size() &&
         path.compare(0, selection.size(), selection) == 0 &&
         path[selection.size()] == '/';
}

} // namespace unpack
