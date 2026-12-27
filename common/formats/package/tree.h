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
#include "common/base/util/regex.h"
#include "common/formats/package/file-list.h"

namespace package {

const size_t NoParent = static_cast<size_t>(-1);

struct Entry {
  Entry() : parent(NoParent), between(false), diskEntries(0) {}

  size_t parent;     // the index of the directory; NoParent for the root
  std::string name;  // empty for the root
  // As walkTree() gives it; info.path is relative to the folder, with '/' and
  // empty for the root.
  platform::TreeEntry info;
  // A directory of collectComponentTree() that only leads to components, or
  // its root.
  bool between;
  uint32_t diskEntries; // of a directory: its entries on disk
};

struct Tree {
  std::string root; // the folder on disk
  // The root first, then a directory before its entries, the names of each
  // directory sorted by their bytes.
  std::vector<Entry> entries;
  std::vector<std::string> warnings; // of TreeRules::accept, without a name
};

// The filter that pkgbuild applies unless others are given.
extern const char *const DefaultTreeFilter;

// What TreeRules::accept says of an entry.
enum Decision {
  TAKE,
  LEAVE_OUT, // with everything below; a 'reason' becomes a warning
  REFUSE     // the collection fails with 'reason'
};

struct TreeRules {
  TreeRules() : maxEntries(10000000) {}

  // An entry that one of these matches is left out with everything below it,
  // and so is a directory that this leaves empty. They are matched against
  // "./path"; one that matches "." fails the collection.
  std::vector<util::Regex> filters;
  // Says whether an entry that passed the filters can go into the package.
  // May be empty.
  std::function<Decision(const Tree &tree, const Entry &entry,
                         std::string &reason)>
      accept;
  // Files and directories that must not go into a package; the collection
  // fails at one of them.
  FileList secrets;
  size_t maxEntries; // without the root
};

// Collects the folder 'root' (a link to a folder is followed). False with the
// reason of a refusal in 'refusal', or with what failed in 'error'; the other
// one is empty. Entry::diskEntries counts also what is left out.
bool collectTree(const std::string &root, const TreeRules &rules, Tree &tree,
                 std::string &refusal, std::string &error);

// Where the components that collectComponentTree() takes are.
struct ComponentLocations {
  std::string root; // the nearest directory that holds all of them
  // The path of each given component below 'root', in the given order.
  std::vector<std::string> paths;
};

// Finds the common folder of the component directories 'components' and their
// paths below it. Links on the way to a component are resolved; a component
// that is a link or no directory is refused. False as collectTree().
bool locateComponents(const std::vector<std::string> &components,
                      ComponentLocations &locations, std::string &refusal,
                      std::string &error);

// As collectTree() of 'locations.root', but of the component directories and
// the directories that lead to them only.
bool collectComponentTree(const ComponentLocations &locations,
                          const TreeRules &rules, Tree &tree,
                          std::string &refusal, std::string &error);

// The path of an entry for a message, on one line and in ASCII: bytes of 0x80
// and above are written as \xNN like the control characters.
std::string printablePath(const std::string &path);

// Opens a file of the collected tree for reading, through its directories.
bool openEntry(const Tree &tree, size_t index, platform::FileReader &reader);

} // namespace package

#endif // OSXCROSS_COMMON_FORMATS_PACKAGE_TREE_H
