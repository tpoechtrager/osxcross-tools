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
 *  exception for OpenSSL; see PlistBuddy/COPYING.                     *
 ***********************************************************************/

#include "command/path.h"

#include <climits>
#include <cstddef>
#include <cstdlib>

namespace command {

namespace {

// An index of an array as atoi() reads it: "x" is 0 and "1x" is 1.
long long toIndex(const std::string &text) {
  return strtoll(text.c_str(), nullptr, 10);
}

// The member 'name' of a dictionary or array, or null.
plist::Value *getMember(plist::Value &container, const std::string &name) {
  if (container.isDict()) {
    for (size_t i = 0; i < container.keys.size(); ++i) {
      if (container.keys[i] == name)
        return &container.values[i];
    }

    return nullptr;
  }

  const long long index = container.isArray() ? toIndex(name) : -1;

  if (index < 0 ||
      static_cast<unsigned long long>(index) >= container.size())
    return nullptr;

  return &container.values[static_cast<size_t>(index)];
}

// The names of 'path' with the empty one of a colon at the end.
std::vector<std::string> getNames(const Path &path) {
  std::vector<std::string> names = path.keys;

  if (path.trailing || names.empty())
    names.emplace_back();

  return names;
}

} // unnamed namespace

Path makePath(const Word &word) {
  Path path;
  path.text = word.text;
  for (const std::string &part : word.parts) {
    if (!part.empty())
      path.keys.push_back(part);
  }

  // ":" alone is the root.
  path.trailing = word.trailing && !path.keys.empty();

  return path;
}

plist::Value *find(plist::Value &root, const std::vector<std::string> &keys) {
  plist::Value *value = &root;

  for (size_t i = 0; value && i < keys.size(); ++i)
    value = getMember(*value, keys[i]);

  return value;
}

Inserted insert(plist::Value &root, const Path &path,
                const plist::Value &value) {
  // At the root, a path without names is the key "".
  const std::vector<std::string> names = getNames(path);
  plist::Value *parent = &root;

  for (size_t i = 0; i + 1 < names.size(); ++i) {
    plist::Value *member = getMember(*parent, names[i]);

    if (!member) {
      if (!parent->isDict())
        return CANNOT;

      parent->set(names[i], plist::makeDict());
      member = getMember(*parent, names[i]);
    }

    parent = member;
  }

  const std::string &last = names.back();

  if (parent->isDict()) {
    if (getMember(*parent, last))
      return EXISTS;

    parent->set(last, value);
    return ADDED;
  }

  if (!parent->isArray())
    return CANNOT;

  if (last.empty()) {
    parent->append(value);
    return ADDED;
  }

  // Apple's tool crashes on negative and huge indexes.
  long long index = toIndex(last);

  if (index < 0 || index > INT_MAX)
    return CANNOT;

  if (static_cast<unsigned long long>(index) > parent->size())
    index = static_cast<long long>(parent->size());

  parent->values.insert(
      parent->values.begin() + static_cast<std::ptrdiff_t>(index), value);
  return ADDED;
}

void erase(plist::Value &root, const Path &path) {
  // With a colon at the end, the member "" or 0 of the entry goes, not the
  // entry itself.
  std::vector<std::string> names = getNames(path);
  const std::string last = names.back();
  names.pop_back();
  plist::Value *parent = find(root, names);

  if (!parent)
    return;

  plist::Value *member = getMember(*parent, last);

  if (!member)
    return;

  if (parent->isDict())
    parent->remove(last);
  else
    parent->values.erase(parent->values.begin() +
                         (member - parent->values.data()));
}

} // namespace command
