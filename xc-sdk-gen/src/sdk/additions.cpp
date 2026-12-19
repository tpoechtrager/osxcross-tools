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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#include "sdk/additions.h"

#include <algorithm>

namespace sdk {

namespace {

const char *const Xcode5Libcxx = "usr/lib/c++/v1";
const char *const Xcode6Libcxx = "usr/include/c++/v1";
const char *const ManDirectory = "usr/share/man";

bool hasDirectory(const std::vector<const ToolchainEntry *> &sorted,
                  const std::string &path) {
  for (const ToolchainEntry *entry : sorted) {
    if (entry->type == ToolchainEntry::DIRECTORY && entry->path == path)
      return true;
  }

  return false;
}

// The path below 'root', or false if it is not below it (or is the root).
bool below(const std::string &path, const std::string &root,
           std::string &rest) {
  if (path.size() <= root.size() + 1 ||
      path.compare(0, root.size(), root) != 0 || path[root.size()] != '/')
    return false;

  rest = path.substr(root.size() + 1);
  return true;
}

bool byPath(const ToolchainEntry *a, const ToolchainEntry *b) {
  return a->path < b->path;
}

} // unnamed namespace

std::vector<std::string> parentDirectories(const std::string &path) {
  std::vector<std::string> parents;
  size_t slash = path.find('/');

  while (slash != std::string::npos) {
    parents.push_back(path.substr(0, slash));
    slash = path.find('/', slash + 1);
  }

  return parents;
}

Additions planAdditions(const std::vector<ToolchainEntry> &toolchain,
                        bool libcxx, bool man) {
  Additions result;
  std::vector<const ToolchainEntry *> sorted;

  for (const ToolchainEntry &entry : toolchain)
    sorted.push_back(&entry);

  std::sort(sorted.begin(), sorted.end(), byPath);

  if (libcxx) {
    std::string root;

    if (hasDirectory(sorted, Xcode5Libcxx))
      root = Xcode5Libcxx;
    else if (hasDirectory(sorted, Xcode6Libcxx))
      root = Xcode6Libcxx;

    for (const ToolchainEntry *entry : sorted) {
      std::string rest;
      Addition addition;
      addition.entry = entry;

      if (!root.empty() && entry->path == root)
        addition.target = Xcode6Libcxx;
      else if (!root.empty() && below(entry->path, root, rest))
        addition.target = std::string(Xcode6Libcxx) + "/" + rest;
      else
        continue;

      result.items.push_back(addition);
    }

    // gen_sdk_package.sh makes the directory for every SDK. Here it only
    // comes with the headers: an SDK without libc++ headers and without
    // a toolchain to take them from gets no empty directory (an SDK that has
    // the directory itself keeps it).
    if (!result.items.empty())
      result.directories.push_back("usr/include/c++");
  }

  if (man && hasDirectory(sorted, ManDirectory)) {
    result.directories.push_back(ManDirectory);

    for (const ToolchainEntry *entry : sorted) {
      std::string rest;

      if (!below(entry->path, ManDirectory, rest))
        continue;

      Addition addition;
      addition.entry = entry;
      addition.target = std::string(ManDirectory) + "/" + rest;
      result.items.push_back(addition);
    }
  }

  return result;
}

} // namespace sdk
