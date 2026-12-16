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

#ifndef OSXCROSS_COMMON_PLATFORM_WINDOWS_PATH_H
#define OSXCROSS_COMMON_PLATFORM_WINDOWS_PATH_H

// The rules of Windows paths as string functions, without any system call.
// platform/win32/ uses them; they are built on every system so that the
// tests can check them everywhere.

#include <cstddef>
#include <string>

namespace platform {
namespace windows {

// "C:\x\y" -> "C:/x/y", "\\srv\share\x" -> "//srv/share/x", the prefixes
// "\\?\" and "\\?\UNC\" are removed.
std::string normalizePath(const std::string &path);

// A path with a drive and a separator ("C:/x"), a UNC path ("//srv/share")
// or one that starts with a separator, which means the current drive.
// "C:x" is relative to the current directory of a drive.
bool isAbsolutePath(const std::string &path);

// 3 for "C:/x", the length of "//srv/share/" for a UNC path, 1 for "/x",
// else 0. Both separators count; the path may be normalized or not.
size_t getRootLength(const std::string &path);

} // namespace windows
} // namespace platform

#endif // OSXCROSS_COMMON_PLATFORM_WINDOWS_PATH_H
