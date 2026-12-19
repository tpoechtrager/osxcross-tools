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

// walkTree() for POSIX systems.

#include "common/base/platform/tree.h"

#include <cerrno>
#include <vector>

#include <sys/stat.h>

// stat() fails with EOVERFLOW for files above 2 GiB if off_t has 32 bits
// (LARGEFILE_FLAGS in common/sources.mk).
static_assert(sizeof(off_t) >= 8, "build with -D_FILE_OFFSET_BITS=64");

namespace platform {

namespace {

// A tree deeper than this is an error: the walk is recursive.
const unsigned MaxDepth = 512;

class Walker {
public:
  Walker(TreeVisitor &visitor, std::string &error)
      : stopped(false), visitor(visitor), error(error) {}

  bool walk(const std::string &directory, const std::string &prefix,
            unsigned depth);

  // A visitor asked to stop the walk.
  bool stopped;

private:
  bool fail(const std::string &path, int code) {
    error = path + ": " + getErrorMessage(code);
    return false;
  }

  TreeVisitor &visitor;
  std::string &error;
};

bool Walker::walk(const std::string &directory, const std::string &prefix,
                  unsigned depth) {
  if (depth > MaxDepth)
    return fail(directory, ELOOP);

  std::vector<DirectoryEntry> names;

  if (!listDirectory(directory, names))
    return fail(directory, errno);

  for (const DirectoryEntry &name : names) {
    const std::string path = directory + "/" + name.name;
    struct stat st;

    if (lstat(path.c_str(), &st))
      return fail(path, errno);

    TreeEntry entry;
    entry.path = prefix + name.name;
    entry.mode = st.st_mode & 07777;
    entry.uid = static_cast<uint32_t>(st.st_uid);
    entry.gid = static_cast<uint32_t>(st.st_gid);
    entry.modificationTime = static_cast<int64_t>(st.st_mtime);

    if (S_ISREG(st.st_mode)) {
      entry.type = FILE_REGULAR;
      entry.size = static_cast<uint64_t>(st.st_size);
    } else if (S_ISDIR(st.st_mode)) {
      entry.type = FILE_DIRECTORY;
    } else if (S_ISLNK(st.st_mode)) {
      entry.type = FILE_SYMLINK;

      if (!readLink(path, entry.link))
        return fail(path, errno);
    } else {
      entry.type = FILE_OTHER;
    }

    const TreeVisitor::Action action = visitor.entry(entry);

    if (action == TreeVisitor::STOP) {
      stopped = true;
      return true;
    }

    if (entry.type == FILE_DIRECTORY && action == TreeVisitor::CONTINUE) {
      if (!walk(path, entry.path + "/", depth + 1))
        return false;

      if (stopped)
        return true;
    }
  }

  return true;
}

} // unnamed namespace

bool walkTree(const std::string &root, TreeVisitor &visitor,
              std::string &error) {
  error.clear();
  struct stat st;

  if (stat(root.c_str(), &st)) {
    error = root + ": " + getErrorMessage(errno);
    return false;
  }

  if (!S_ISDIR(st.st_mode)) {
    error = root + ": " + getErrorMessage(ENOTDIR);
    return false;
  }

  Walker walker(visitor, error);
  return walker.walk(root, std::string(), 0);
}

} // namespace platform
