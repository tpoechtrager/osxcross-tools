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

#ifndef OSXCROSS_COMMON_BASE_UTIL_FILE_H
#define OSXCROSS_COMMON_BASE_UTIL_FILE_H

// Files and paths. The functions return false and set errno on failure.

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/base/util/bytes.h"

namespace util {

bool readFile(const std::string &path, Bytes &data);

// Reads a file that comes from someone else, such as the content of a
// bundle. Fails for anything but a regular file (or a link to one): with
// EISDIR for a directory, with ENOTSUP for a FIFO, which could block forever,
// or a device, which may have no end.
bool readRegularFile(const std::string &path, Bytes &data);

// The same with a limit: fails with EFBIG for a larger file, of which no more
// than one byte beyond the limit is read. Without followLinks, a symbolic link
// fails.
bool readRegularFile(const std::string &path, Bytes &data, size_t limit,
                     bool followLinks);

// The first 'count' bytes of a regular file, or all of a shorter one.
bool readRegularFileStart(const std::string &path, Bytes &data, size_t count,
                          bool followLinks);

// Replaces a file, or creates it. The data is written to a new file next to
// it, which is then renamed, so that a program that has the old file open keeps
// its content and a failure leaves the old file. The new file has the metadata
// of the old one (platform::createReplacement()). A symbolic link is followed.
// Fails if the directory is not writable, or if one of the attributes cannot be
// set.
bool replaceFile(const std::string &path, const Bytes &data,
                 const std::vector<platform::Attribute> &attributes =
                     std::vector<platform::Attribute>());

// The same, with data that 'content' writes (it returns false with errno set).
bool replaceFile(const std::string &path,
                 const std::function<bool(platform::FileWriter &)> &content,
                 const std::vector<platform::Attribute> &attributes =
                     std::vector<platform::Attribute>());

// Creates or overwrites a file ("-" is the standard output).
bool writeFile(const std::string &path, const Bytes &data);

bool isDirectory(const std::string &path);
bool isRegularFile(const std::string &path);
bool isSymlink(const std::string &path);
bool isExecutable(const std::string &path);
bool pathExists(const std::string &path);

// The target of a symbolic link.
bool readLink(const std::string &path, std::string &target);

// The names in a directory without "." and "..", sorted by their bytes.
bool listDirectory(const std::string &path, std::vector<std::string> &names);

bool makeDirectory(const std::string &path);
// Creates the directory and its parents.
bool makeDirectories(const std::string &path);
// Deletes a file, a symbolic link or a directory with everything in it.
// True if nothing is left at the path.
bool removeTree(const std::string &path);
// Copies a file, a symbolic link (as a link) or a directory with everything
// in it to 'to', which must not exist. Names that match one of the shell
// patterns of 'excludes' (matchGlob()) are left out at every level. Files and
// directories keep their permissions.
bool copyTree(const std::string &from, const std::string &to,
              const std::vector<std::string> &excludes);
// Creates a symbolic link to target at path, replacing a file or link that
// is there. A directory at path is not followed but kept, and fails.
bool makeSymlink(const std::string &target, const std::string &path);
// The time of the last modification in nanoseconds, following symbolic
// links.
bool getModificationTime(const std::string &path, int64_t &time);
// Sets the time of the last access and modification to now.
bool touchFile(const std::string &path);
bool setMode(const std::string &path, unsigned mode);

// The absolute path with symbolic links resolved; the path itself if that
// fails.
std::string getRealPath(const std::string &path);

// "a/b/c" -> "c"; trailing slashes are ignored.
std::string getBaseName(const std::string &path);

// "a/b/c" -> "a/b"; "c" -> ".".
std::string getDirName(const std::string &path);

// "a" + "b" -> "a/b".
std::string joinPath(const std::string &dir, const std::string &name);

} // namespace util

#endif // OSXCROSS_COMMON_BASE_UTIL_FILE_H
