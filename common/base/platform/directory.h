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
#include <functional>
#include <string>
#include <vector>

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

// The most descriptors that the process may have open at once (RLIMIT_NOFILE);
// 0 if it is not known.
unsigned getDescriptorLimit();

class Directory {
public:
  Directory();
  ~Directory(); // closes the directory
  Directory(const Directory &) = delete;
  Directory &operator=(const Directory &) = delete;

  // Opens an existing directory by its path. The last component must not be
  // a symbolic link (also not one that points to a directory).
  bool openRoot(const std::string &path);

  // Makes 'other' another handle of this directory; 'other' is closed first.
  bool duplicate(Directory &other) const;

  // Opens an existing subdirectory; 'child' is closed first. Fails if the
  // name is a symbolic link, also one to a directory (errno ELOOP, ENOTDIR or
  // EMLINK, depending on the system). 'child' must be another object.
  bool openChild(const std::string &name, Directory &child);

  // Creates a subdirectory, which must not exist (errno EEXIST if it does,
  // also for a link), and opens it. It is created with the permission bits
  // 0700, also if the umask of getUmask() removes some of them, so that it
  // can be entered; setMode() gives it its final mode. createFile() does the
  // same with 0600. A later change of the umask is not seen.
  bool makeChild(const std::string &name, Directory &child);

  // Creates a new regular file with the permission bits 0600, open for
  // writing. The file must not exist (errno EEXIST if it does, also for a
  // link, which is never followed). The writer is closed first.
  bool createFile(const std::string &name, FileWriter &writer);

  // Opens an existing regular file for reading; a symbolic link is refused.
  bool openFile(const std::string &name, FileReader &reader);

  // Creates a new regular file like createFile() under a name that no entry
  // has yet: ".xc-unpack-" and 16 random hex digits, in 'name'. Gives up
  // after 100 names that are taken (errno EEXIST). For a file that replaces
  // another one with renameEntry() once it is written.
  bool makeTempFile(FileWriter &writer, std::string &name);

  // Creates a symbolic link with this target, as stored. The name must not
  // exist.
  bool makeSymlink(const std::string &target, const std::string &name);

  // Creates a hard link with the name 'name' to the entry 'source' of the
  // directory 'from'. The name must not exist (errno EEXIST). A symbolic link
  // at 'source' is linked itself, not followed. Fails for example with EMLINK,
  // EPERM, ENOTSUP, EOPNOTSUPP or EXDEV where no link can be made.
  bool makeHardLink(const Directory &from, const std::string &source,
                    const std::string &name);

  // Like makeHardLink() under a temporary name, as makeTempFile().
  bool makeTempHardLink(const Directory &from, const std::string &source,
                        std::string &name);

  // Like makeSymlink() under a temporary name, as makeTempFile().
  bool makeTempSymlink(const std::string &target, std::string &name);

  // Renames an entry of this directory to another name of it. An entry that
  // has the new name is replaced in one step, unless it is a directory and
  // the old entry is not (errno EISDIR) or the other way round (ENOTDIR). A
  // link is never followed, neither the old nor the new one. A failure
  // leaves both names as they were, except on a network file system that
  // reports an error after the rename was done.
  bool renameEntry(const std::string &from, const std::string &to);

  // The names of the entries without "." and "..", sorted by their bytes. A
  // name counts for its size plus 64 bytes. Fails with errno EFBIG when the
  // names would need more than 'maxBytes', and with the error of readdir()
  // if reading stops early. The directory stream is closed before the call
  // returns.
  bool listNames(std::vector<std::string> &names, uint64_t maxBytes) const;

  // The device and the file number of this directory (as FileInfo::device
  // and FileInfo::file).
  bool getIdentity(uint64_t &device, uint64_t &file) const;

  // Describes the entry itself, also a symbolic link; fails with ENOENT if
  // there is none.
  bool getInfo(const std::string &name, FileInfo &info) const;

  // The target of the symbolic link 'name', as stored. Fails with EINVAL if
  // the entry is not a symbolic link and with ENAMETOOLONG for a target of
  // more than 65536 bytes.
  bool readSymlink(const std::string &name, std::string &target) const;

  // Deletes a file or a symbolic link, not a directory.
  bool removeFile(const std::string &name);

  // Deletes an empty directory.
  bool removeDirectory(const std::string &name);

  // Whether the directory has no entries.
  bool isEmpty(bool &empty) const;

  // The permission bits of this directory (mode & 0777, without the umask
  // bits, unless 'applyUmask' is false); the special bits are never set.
  bool setMode(unsigned mode, bool applyUmask = true);

  // The modification time of this directory; the access time stays.
  bool setModificationTime(int64_t seconds, uint32_t nanoseconds = 0);

  // The modification time of a symbolic link of this directory. Not every
  // system and file system can do it (errno ENOSYS or EOPNOTSUPP).
  bool setSymlinkModificationTime(const std::string &name, int64_t seconds,
                                  uint32_t nanoseconds = 0);

  // Sets the owner and group of this directory. Fails with EPERM for an
  // owner that the process may not give away.
  bool setOwner(uint32_t user, uint32_t group);

  // The same for the symbolic link 'name' itself.
  bool setSymlinkOwner(const std::string &name, uint32_t user,
                       uint32_t group);

  void swap(Directory &other);
  void close();
  bool isOpen() const { return handle != -1; }

  intptr_t handle; // the descriptor; -1 if not open
};

// Set the metadata of a file that is open, through its descriptor, so that a
// name that was replaced in the meantime is not touched. The mode is the
// permission bits as for Directory::setMode(). Call them before close().
bool setFileMode(FileWriter &writer, unsigned mode, bool applyUmask = true);
bool setFileModificationTime(FileWriter &writer, int64_t seconds,
                             uint32_t nanoseconds = 0);
// Also for a file that is open for reading, if the caller owns it.
bool setFileModificationTime(FileReader &reader, int64_t seconds,
                             uint32_t nanoseconds = 0);
// As Directory::setOwner().
bool setFileOwner(FileWriter &writer, uint32_t user, uint32_t group);

// Writes a file that replaces another one, such as one made with
// createFile(), as createReplacement() does it: 'content' writes it, then it
// gets the owner, group, mode and attributes of 'original' (nothing if
// 'original' is not open) and is flushed. The caller closes the writer,
// removes the file if anything fails and renames it otherwise.
bool fillReplacement(FileReader &original, FileWriter &writer,
                     const std::function<bool(FileWriter &)> &content);

} // namespace platform

#endif // OSXCROSS_COMMON_BASE_PLATFORM_DIRECTORY_H
