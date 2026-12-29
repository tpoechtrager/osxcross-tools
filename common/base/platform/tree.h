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

// Walking a directory tree with the metadata that an archive needs. The walk
// goes through open directories (platform/directory.h), so that no link
// inside of the tree is followed and paths may be long. Only POSIX systems
// have the owner ids and the link targets of a tree; the Windows
// implementation fails with a message.

#include <cstdint>
#include <string>

#include "common/base/platform/platform.h"

namespace platform {

class Directory;

struct TreeEntry {
  TreeEntry()
      : type(FILE_NONE), mode(0), uid(0), gid(0), modificationTime(0),
        nanoseconds(0), size(0), device(0), file(0), linkCount(0),
        special(NOT_SPECIAL), directory(nullptr) {}

  // From the root of the walk, with '/' as separator and without a leading
  // "./". The root itself is not an entry.
  std::string path;
  FileType type;
  unsigned mode; // the permission bits (07777)
  uint32_t uid;
  uint32_t gid;
  int64_t modificationTime; // seconds since 1970-01-01
  uint32_t nanoseconds;     // of the second in modificationTime
  uint64_t size;            // of a regular file; 0 for the other types
  std::string link;         // FILE_SYMLINK: the target as stored
  uint64_t device;          // with 'file', the same for two names of a file
  uint64_t file;
  unsigned linkCount;       // names of the file
  SpecialKind special;      // FILE_OTHER
  // The open directory that holds the entry and the name in it, only during
  // the calls of the visitor; null and empty for the root.
  Directory *directory;
  std::string name;
};

class TreeVisitor {
public:
  enum Action {
    CONTINUE, // go on, into a directory
    SKIP,     // do not enter this directory (CONTINUE for other types)
    STOP      // end the walk; walkTree() returns true
  };

  virtual ~TreeVisitor() {}

  // The root itself, with an empty path, before its entries. False ends the
  // walk, as STOP does.
  virtual bool root(const TreeEntry &) { return true; }

  virtual Action entry(const TreeEntry &entry) = 0;

  // After the entries of a directory for which entry() returned CONTINUE,
  // also if the directory could not be read and failed() let the walk go on.
  // Not called once the walk was stopped or failed.
  virtual void leave(const TreeEntry &) {}

  // An entry cannot be examined or a directory cannot be read; 'path' is the
  // root and the path of the entry. True goes on without it, false ends the
  // walk with the error.
  virtual bool failed(const std::string &, int) { return false; }
};

// Calls the visitor for every entry below 'root' (a directory; a symbolic
// link to one is followed only at the root). The entries come in the order of
// a depth-first walk with the names of each directory sorted by their bytes,
// and a directory before what is in it. Symbolic links are not followed.
// False with a message, which starts with the path that failed, if a
// directory cannot be read or an entry cannot be examined.
bool walkTree(const std::string &root, TreeVisitor &visitor,
              std::string &error);

// Describes 'path' as walkTree() describes its root, or what a symbolic link
// at 'path' points to if 'followLinks'. The path of the entry is empty. False
// with errno set.
bool getTreeEntry(const std::string &path, bool followLinks, TreeEntry &entry);

// Opens the file at 'path' (names separated by '/') below the directory
// 'root' through the directories on the way, so that no link is followed. A
// link at 'root' is followed. False with errno set.
bool openFileBelow(const std::string &root, const std::string &path,
                   FileReader &reader);

// Describes the entry at 'path' below 'root' itself, also a link.
bool getFileInfoBelow(const std::string &root, const std::string &path,
                      FileInfo &info);

} // namespace platform

#endif // OSXCROSS_COMMON_BASE_PLATFORM_TREE_H
