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

#include <fcntl.h>
#include <sys/stat.h>

#include "common/base/platform/directory.h"
#include "common/base/platform/posix/native.h"

// stat() fails with EOVERFLOW for files above 2 GiB if off_t has 32 bits
// (LARGEFILE_FLAGS in common/sources.mk).
static_assert(sizeof(off_t) >= 8, "build with -D_FILE_OFFSET_BITS=64");

namespace platform {

namespace {

// A tree deeper than this is an error: the walk is recursive and holds a
// descriptor for each level.
const unsigned MaxDepth = 512;
const uint64_t MaxNameBytes = 1ull << 30;

void describe(const struct stat &st, TreeEntry &entry) {
  const int64_t nanoseconds = posix::getModificationTime(st);
  entry.mode = st.st_mode & 07777;
  entry.uid = static_cast<uint32_t>(st.st_uid);
  entry.gid = static_cast<uint32_t>(st.st_gid);
  entry.modificationTime = static_cast<int64_t>(st.st_mtime);
  entry.nanoseconds = static_cast<uint32_t>(
      ((nanoseconds % 1000000000) + 1000000000) % 1000000000);
  entry.device = static_cast<uint64_t>(st.st_dev);
  entry.file = static_cast<uint64_t>(st.st_ino);
  entry.linkCount = static_cast<unsigned>(st.st_nlink);

  if (S_ISREG(st.st_mode)) {
    entry.type = FILE_REGULAR;
    entry.size = static_cast<uint64_t>(st.st_size);
  } else if (S_ISDIR(st.st_mode)) {
    entry.type = FILE_DIRECTORY;
  } else if (S_ISLNK(st.st_mode)) {
    entry.type = FILE_SYMLINK;
  } else {
    entry.type = FILE_OTHER;
    entry.special = S_ISFIFO(st.st_mode)   ? SPECIAL_FIFO
                    : S_ISSOCK(st.st_mode) ? SPECIAL_SOCKET
                                           : SPECIAL_DEVICE;
  }
}

// Whether the open directory is the one that stat() described.
bool isSameDirectory(const Directory &dir, const struct stat &st) {
  struct stat opened;
  return fstat(static_cast<int>(dir.handle), &opened) == 0 &&
         opened.st_dev == st.st_dev && opened.st_ino == st.st_ino;
}

class Walker {
public:
  Walker(TreeVisitor &visitor, std::string &error)
      : stopped(false), visitor(visitor), error(error) {}

  // 'path' is that of the directory 'dir' for messages, 'prefix' the start of
  // the paths of its entries.
  bool walk(Directory &dir, const std::string &path, const std::string &prefix,
            unsigned depth);

  bool fail(const std::string &path, int code) {
    error = path + ": " + getErrorMessage(code);
    return false;
  }

  // Whether the visitor goes on after the error; else the walk fails.
  bool skip(const std::string &path, int code) {
    return visitor.failed(path, code) || fail(path, code);
  }

  // A visitor asked to stop the walk.
  bool stopped;

private:
  TreeVisitor &visitor;
  std::string &error;
};

bool Walker::walk(Directory &dir, const std::string &path,
                  const std::string &prefix, unsigned depth) {
  std::vector<std::string> names;

  if (!dir.listNames(names, MaxNameBytes))
    return skip(path, errno);

  for (const std::string &name : names) {
    const std::string full = path + "/" + name;
    struct stat st;

    if (fstatat(static_cast<int>(dir.handle), name.c_str(), &st,
                AT_SYMLINK_NOFOLLOW)) {
      if (!skip(full, errno))
        return false;

      continue;
    }

    TreeEntry entry;
    entry.path = prefix + name;
    entry.name = name;
    entry.directory = &dir;
    describe(st, entry);

    if (entry.type == FILE_SYMLINK) {
      struct stat after;

      if (!dir.readSymlink(name, entry.link) ||
          fstatat(static_cast<int>(dir.handle), name.c_str(), &after,
                  AT_SYMLINK_NOFOLLOW)) {
        if (!skip(full, errno))
          return false;

        continue;
      }

      // Target and description belong to one link, or the tree changed.
      if (after.st_dev != st.st_dev || after.st_ino != st.st_ino ||
          !S_ISLNK(after.st_mode)) {
        if (!skip(full, ESTALE))
          return false;

        continue;
      }
    }

    const TreeVisitor::Action action = visitor.entry(entry);

    if (action == TreeVisitor::STOP) {
      stopped = true;
      return true;
    }

    if (entry.type == FILE_DIRECTORY && action == TreeVisitor::CONTINUE) {
      Directory child;
      int code = 0;

      if (depth >= MaxDepth)
        code = ELOOP;
      else if (!dir.openChild(name, child))
        code = errno;
      else if (!isSameDirectory(child, st))
        code = ESTALE;

      if (code != 0) {
        if (!skip(full, code))
          return false;
      } else if (!walk(child, full, entry.path + "/", depth + 1)) {
        return false;
      }

      if (stopped)
        return true;

      visitor.leave(entry);
    }
  }

  return true;
}

// openRoot() refuses a link as the last component; "." follows it.
bool openFollowing(const std::string &root, Directory &dir) {
  return dir.openRoot(root + "/.");
}

// Opens the directory that holds the last name of 'path' below 'root'.
bool openParent(const std::string &root, const std::string &path,
                Directory &parent, std::string &name) {
  Directory next;

  if (!openFollowing(root, parent))
    return false;

  size_t start = 0;

  for (size_t slash = path.find('/'); slash != std::string::npos;
       slash = path.find('/', start)) {
    if (!parent.openChild(path.substr(start, slash - start), next))
      return false;

    parent.swap(next);
    start = slash + 1;
  }

  name = path.substr(start);
  return true;
}

} // unnamed namespace

bool walkTree(const std::string &root, TreeVisitor &visitor,
              std::string &error) {
  error.clear();
  Walker walker(visitor, error);
  struct stat st;

  if (stat(root.c_str(), &st))
    return walker.fail(root, errno);

  if (!S_ISDIR(st.st_mode))
    return walker.fail(root, ENOTDIR);

  Directory dir;

  if (!openFollowing(root, dir))
    return walker.fail(root, errno);

  if (!isSameDirectory(dir, st))
    return walker.fail(root, ESTALE);

  TreeEntry entry;
  describe(st, entry);

  if (!visitor.root(entry))
    return true;

  return walker.walk(dir, root, std::string(), 0);
}

bool getTreeEntry(const std::string &path, bool followLinks,
                  TreeEntry &entry) {
  struct stat st;

  if (followLinks ? stat(path.c_str(), &st) : lstat(path.c_str(), &st))
    return false;

  entry = TreeEntry();
  describe(st, entry);
  return entry.type != FILE_SYMLINK || readLink(path, entry.link);
}

bool openFileBelow(const std::string &root, const std::string &path,
                   FileReader &reader) {
  Directory parent;
  std::string name;
  return openParent(root, path, parent, name) &&
         parent.openFile(name, reader);
}

bool getFileInfoBelow(const std::string &root, const std::string &path,
                      FileInfo &info) {
  Directory parent;
  std::string name;
  return openParent(root, path, parent, name) && parent.getInfo(name, info);
}

} // namespace platform
