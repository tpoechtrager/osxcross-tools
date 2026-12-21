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

#include "common/codesign/signature/resources.h"

#include <algorithm>
#include <utility>

#include "common/base/plist/plist.h"

namespace signature {

namespace {

bool validPath(const std::string &path) {
  if (path.find('\0') != std::string::npos)
    return false;

  size_t start = 0;

  for (;;) {
    const size_t end = path.find('/', start);
    const size_t size = (end == std::string::npos ? path.size() : end) - start;

    if (!size || path.compare(start, size, ".") == 0 ||
        path.compare(start, size, "..") == 0)
      return false;

    if (end == std::string::npos)
      return true;

    start = end + 1;
  }
}

bool readSeal(plist::Value &value, ResourceSeal &seal) {
  if (value.type == plist::Value::DATA) {
    seal.digest.swap(value.string);
    return seal.digest.size() == 20;
  }

  if (!value.isDict())
    return false;

  bool optional = false;
  bool cdHash = false;
  bool requirement = false;
  std::string *sha1 = nullptr, *sha256 = nullptr;

  for (size_t i = 0; i < value.size(); ++i) {
    const std::string &key = value.keys[i];
    plist::Value &item = value.values[i];

    if (key == "optional" && !optional && item.type == plist::Value::BOOLEAN)
      optional = true;
    else if (key == "hash" && !sha1 && item.type == plist::Value::DATA &&
             item.string.size() == 20)
      sha1 = &item.string;
    else if (key == "hash2" && !sha256 && item.type == plist::Value::DATA &&
             item.string.size() == 32)
      sha256 = &item.string;
    else if (key == "cdhash" && !cdHash && item.type == plist::Value::DATA &&
             item.string.size() == 20)
      cdHash = true;
    else if (key == "requirement" && !requirement && item.isString() &&
             !item.string.empty())
      requirement = true;
    else if (key == "symlink" && !seal.symlink && item.isString() &&
             !item.string.empty() &&
             item.string.find('\0') == std::string::npos) {
      seal.symlink = true;
      seal.target.swap(item.string);
    } else {
      return false;
    }
  }

  if (sha1 || sha256)
    seal.digest.swap(sha256 ? *sha256 : *sha1);

  const bool file = !seal.digest.empty();
  const bool nested = cdHash || requirement;
  return file + seal.symlink + nested == 1;
}

} // unnamed namespace

bool parseResourceSeals(const util::Bytes &resources, ResourceSeals &seals,
                        std::string &error) {
  seals.clear();
  plist::Value root;

  if (!plist::parse(util::toString(resources), root) || !root.isDict()) {
    error = "invalid CodeResources property list";
    return false;
  }

  auto key = std::find(root.keys.begin(), root.keys.end(), "files2");

  if (key == root.keys.end()) {
    error = "no files2 in CodeResources, the SDKs are not sealed";
    return false;
  }

  plist::Value &files = root.values[key - root.keys.begin()];

  if (!files.isDict() || !files.size() ||
      std::find(key + 1, root.keys.end(), "files2") != root.keys.end()) {
    error = "invalid files2 dictionary in CodeResources";
    return false;
  }

  ResourceSeals result;

  for (size_t i = 0; i < files.size(); ++i) {
    std::string &path = files.keys[i];
    ResourceSeal seal;

    if (!validPath(path) || !readSeal(files.values[i], seal)) {
      error = "invalid resource path or seal in CodeResources";
      return false;
    }

    if (!result.emplace(std::move(path), std::move(seal)).second) {
      error = "duplicate path in CodeResources";
      return false;
    }
  }

  seals.swap(result);
  return true;
}

} // namespace signature
