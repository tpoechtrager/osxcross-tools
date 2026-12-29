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
 *  exception for OpenSSL; see plutil/COPYING.                         *
 ***********************************************************************/

#include "edit/keypath.h"

#include <climits>

namespace edit {

std::vector<std::string> splitKeyPath(const std::string &path) {
  std::vector<std::string> parts(1);

  for (size_t i = 0; i < path.size(); ++i) {
    if (path[i] == '\\' && i + 1 < path.size() && path[i + 1] == '.')
      parts.back() += path[++i];
    else if (path[i] == '.')
      parts.emplace_back();
    else
      parts.back() += path[i];
  }

  return parts;
}

bool parseIndex(const std::string &text, long long &index) {
  size_t pos = 0;
  const bool negative = !text.empty() && text[0] == '-';

  if (!text.empty() && (text[0] == '+' || text[0] == '-'))
    ++pos;

  if (pos == text.size())
    return false;

  long long number = 0;

  for (; pos < text.size(); ++pos) {
    if (text[pos] < '0' || text[pos] > '9')
      return false;

    const int digit = text[pos] - '0';
    number = number > (LLONG_MAX - digit) / 10 ? LLONG_MAX
                                               : number * 10 + digit;
  }

  index = negative ? -number : number;
  return true;
}

plist::Value *getMember(plist::Value &container, const std::string &part) {
  if (container.isDict()) {
    for (size_t i = 0; i < container.keys.size(); ++i) {
      if (container.keys[i] == part)
        return &container.values[i];
    }

    return nullptr;
  }

  long long index;

  if (!container.isArray() || !parseIndex(part, index) || index < 0 ||
      static_cast<unsigned long long>(index) >= container.size())
    return nullptr;

  return &container.values[static_cast<size_t>(index)];
}

const plist::Value *find(const plist::Value &root, const std::string &path) {
  // getMember() changes nothing.
  plist::Value *value = const_cast<plist::Value *>(&root);

  for (const std::string &part : splitKeyPath(path)) {
    value = getMember(*value, part);

    if (!value)
      break;
  }

  return value;
}

} // namespace edit
