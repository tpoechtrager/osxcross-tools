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

#ifndef OSXCROSS_COMMON_BASE_PLATFORM_DIRECTORY_H
#define OSXCROSS_COMMON_BASE_PLATFORM_DIRECTORY_H

// A directory that is opened once and used by the names of its entries, for
// writing a tree that comes from an untrusted source (an archive). Every
// operation takes one name, never a path, and does not follow a symbolic
// link at that name, so that a name cannot lead out of the directory. The
// ancestors of the path that openRoot() gets are trusted: they are resolved
// as the system does it. Other processes that change the tree while it is
// written are not covered.
//
// The functions are for POSIX systems; on Windows every call fails with
// ENOSYS. Functions that return bool set errno on failure.

#include <cstdint>
#include <string>

#include "common/base/platform/platform.h"

namespace platform {

// True if the name can be given to the functions of Directory: it is not
// empty, not "." or "..", and has neither '/' nor NUL. They check it
// themselves and fail with EINVAL.
bool isValidDirectoryEntryName(const std::string &name);

// The umask of the process, read once (on the first call; later changes are
// not seen). The permission bits that Directory and the functions below set
// have it removed, as open() and mkdir() do.
unsigned getUmask();

class Directory {
public:
  Directory();
  ~Directory(); // closes the directory
  Directory(const Directory &) = delete;
  Directory &operator=(const Directory &) = delete;

  // Opens an existing directory by its path. The last component must not be
  // a symbolic link (also not one that points to a directory).
  bool openRoot(const std::string &path);

  // Opens an existing subdirectory; 'child' is closed first. Fails if the
  // name is a symbolic link, also one to a directory (errno ELOOP, ENOTDIR or
  // EMLINK, depending on the system). 'child' must be another object.
  bool openChild(const std::string &name, Directory &child);

  // Creates a subdirectory, which must not exist (errno EEXIST if it does,
  // also for a link), and opens it. It is created with the permission bits
  // 0700 whatever the umask is, so that it can be entered; setMode() gives it
  // its final mode.
  bool makeChild(const std::string &name, Directory &child);

  // Creates a new regular file with the permission bits 0600, open for
  // writing. The file must not exist (errno EEXIST if it does, also for a
  // link, which is never followed). The writer is closed first.
  bool createFile(const std::string &name, FileWriter &writer);

  // Opens an existing regular file for reading; a symbolic link is refused.
  bool openFile(const std::string &name, FileReader &reader);

  // Creates a symbolic link with this target, as stored. The name must not
  // exist.
  bool makeSymlink(const std::string &target, const std::string &name);

  // Describes the entry itself, also a symbolic link; fails with ENOENT if
  // there is none.
  bool getInfo(const std::string &name, FileInfo &info) const;

  // Deletes a file or a symbolic link, not a directory.
  bool removeFile(const std::string &name);

  // Whether the directory has no entries.
  bool isEmpty(bool &empty) const;

  // The permission bits of this directory (mode & 0777, without the umask
  // bits); the special bits are never set.
  bool setMode(unsigned mode);

  // The modification time of this directory; the access time stays.
  bool setModificationTime(int64_t seconds, uint32_t nanoseconds = 0);

  // The modification time of a symbolic link of this directory. Not every
  // system and file system can do it (errno ENOSYS or EOPNOTSUPP).
  bool setSymlinkModificationTime(const std::string &name, int64_t seconds,
                                  uint32_t nanoseconds = 0);

  void swap(Directory &other);
  void close();
  bool isOpen() const { return handle != -1; }

  intptr_t handle; // the descriptor; -1 if not open
};

// Set the metadata of a file that is open, through its descriptor, so that a
// name that was replaced in the meantime is not touched. The mode is the
// permission bits as for Directory::setMode(). Call them before close().
bool setFileMode(FileWriter &writer, unsigned mode);
bool setFileModificationTime(FileWriter &writer, int64_t seconds,
                             uint32_t nanoseconds = 0);

} // namespace platform

#endif // OSXCROSS_COMMON_BASE_PLATFORM_DIRECTORY_H
