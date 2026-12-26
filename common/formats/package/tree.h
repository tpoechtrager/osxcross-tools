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


#ifndef OSXCROSS_COMMON_FORMATS_PACKAGE_TREE_H
#define OSXCROSS_COMMON_FORMATS_PACKAGE_TREE_H

// The entries of a folder that goes into a package, collected with
// platform::walkTree(): no link in the folder is followed.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "common/base/platform/tree.h"

namespace package {

const size_t NoParent = static_cast<size_t>(-1);

struct Entry {
  Entry() : parent(NoParent), diskEntries(0) {}

  size_t parent;     // the index of the directory; NoParent for the root
  std::string name;  // empty for the root
  // As walkTree() gives it; info.path is relative to the folder, with '/' and
  // empty for the root.
  platform::TreeEntry info;
  uint32_t diskEntries; // of a directory: its entries on disk
};

struct Tree {
  std::string root; // the folder on disk
  // The root first, then a directory before its entries, the names of each
  // directory sorted by their bytes.
  std::vector<Entry> entries;
};

struct TreeRules {
  TreeRules() : maxEntries(10000000) {}

  // Says whether an entry can go into the package; if not, the collection
  // stops with the text of 'refusal'. May be empty.
  std::function<bool(const Tree &tree, const Entry &entry,
                     std::string &refusal)>
      accept;
  size_t maxEntries; // without the root
};

// Collects the folder 'root' (a link to a folder is followed). False with the
// text of TreeRules::accept in 'refusal', or with what failed in 'error'; the
// other one is empty.
bool collectTree(const std::string &root, const TreeRules &rules, Tree &tree,
                 std::string &refusal, std::string &error);

// The path of an entry for a message, on one line and in ASCII: bytes of 0x80
// and above are written as \xNN like the control characters.
std::string printablePath(const std::string &path);

// Opens a file of the collected tree for reading, through its directories.
bool openEntry(const Tree &tree, size_t index, platform::FileReader &reader);

} // namespace package

#endif // OSXCROSS_COMMON_FORMATS_PACKAGE_TREE_H
