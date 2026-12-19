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

#ifndef OSXCROSS_COMMON_BASE_PLATFORM_TREE_H
#define OSXCROSS_COMMON_BASE_PLATFORM_TREE_H

// Walking a directory tree with the metadata that a tar archive needs. Only
// POSIX systems have the owner ids and the link targets of a tree; the Windows
// implementation fails with a message.

#include <cstdint>
#include <string>

#include "common/base/platform/platform.h"

namespace platform {

struct TreeEntry {
  TreeEntry()
      : type(FILE_NONE), mode(0), uid(0), gid(0), modificationTime(0),
        size(0) {}

  // From the root of the walk, with '/' as separator and without a leading
  // "./". The root itself is not an entry.
  std::string path;
  FileType type;
  unsigned mode; // the permission bits (07777)
  uint32_t uid;
  uint32_t gid;
  int64_t modificationTime; // seconds since 1970-01-01
  uint64_t size;            // of a regular file; 0 for the other types
  std::string link;         // FILE_SYMLINK: the target as stored
};

class TreeVisitor {
public:
  enum Action {
    CONTINUE, // go on, into a directory
    SKIP,     // do not enter this directory (CONTINUE for other types)
    STOP      // end the walk; walkTree() returns true
  };

  virtual ~TreeVisitor() {}

  virtual Action entry(const TreeEntry &entry) = 0;
};

// Calls the visitor for every entry below 'root' (a directory; a symbolic
// link to one is followed only at the root). The entries come in the order of
// a depth-first walk with the names of each directory sorted by their bytes,
// and a directory before what is in it. Symbolic links are not followed.
// False with a message, which starts with the path that failed, if a
// directory cannot be read or an entry cannot be examined.
bool walkTree(const std::string &root, TreeVisitor &visitor,
              std::string &error);

} // namespace platform

#endif // OSXCROSS_COMMON_BASE_PLATFORM_TREE_H
