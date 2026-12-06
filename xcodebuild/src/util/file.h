/***********************************************************************
 *  OSXCross xcodebuild                                                *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xcodebuild/COPYING.                     *
 ***********************************************************************/

#ifndef OSXCROSS_XCODEBUILD_UTIL_FILE_H
#define OSXCROSS_XCODEBUILD_UTIL_FILE_H

// Files and paths. The functions return false and set errno on failure.

#include <string>
#include <vector>

#include "util/bytes.h"

namespace util {

bool readFile(const std::string &path, Bytes &data);

// Replaces the content of an existing file and keeps its mode. The data is
// written to a new file next to it, which is then renamed, so that a
// program that has the old file open keeps its content and a failure
// leaves the old file. If the directory is not writable, the file is
// overwritten in place.
bool replaceFile(const std::string &path, const Bytes &data);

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

#endif // OSXCROSS_XCODEBUILD_UTIL_FILE_H
