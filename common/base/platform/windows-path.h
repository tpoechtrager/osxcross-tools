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

#ifndef OSXCROSS_COMMON_BASE_PLATFORM_WINDOWS_PATH_H
#define OSXCROSS_COMMON_BASE_PLATFORM_WINDOWS_PATH_H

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

// "C:/x/y" -> "C:\x\y". The path may have the long prefix already.
std::string toNativeSeparators(const std::string &path);

// The long form of an absolute path with '\' (a result of
// toNativeSeparators()), which Windows accepts beyond 259 characters:
// "C:\x" -> "\\?\C:\x", "\\srv\share\x" -> "\\?\UNC\srv\share\x". Other
// paths and paths with the prefix are returned unchanged.
std::string addLongPathPrefix(const std::string &path);

// The path that a symbolic link at 'linkPath' points to: an absolute target
// as it is, a relative one from the directory of the link. "." and ".."
// are removed (the directory of the link has no links in it, the caller
// has replaced them already). The paths use '/'.
std::string resolveLinkTarget(const std::string &linkPath,
                              const std::string &target);

// UTF-8 and UTF-16 for the system calls with wide characters. Bytes that
// are not UTF-8 and unpaired surrogates become U+FFFD.
std::u16string utf8ToUtf16(const std::string &text);
std::string utf16ToUtf8(const std::u16string &text);

} // namespace windows
} // namespace platform

#endif // OSXCROSS_COMMON_BASE_PLATFORM_WINDOWS_PATH_H
