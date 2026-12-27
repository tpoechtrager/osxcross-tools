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

#ifndef OSXCROSS_COMMON_BASE_PLATFORM_WIN32_NATIVE_H
#define OSXCROSS_COMMON_BASE_PLATFORM_WIN32_NATIVE_H

// What the files of platform/win32/ share: the conversion between the
// strings of the tools (UTF-8, '/') and those of Windows (UTF-16, '\').

#include <string>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include <windows.h>

namespace platform {

struct FileInfo;
namespace win32 {

// A path of the tools for the functions with wide characters. Paths that
// are longer than MAX_PATH get the prefix "\\?\".
std::wstring toNativePath(const std::string &path);

// toNativePath() with the symbolic links of 'path' replaced by their targets,
// since Windows cannot follow the ones that Linux makes. 'followLast' does
// this for the last component too.
std::wstring toLinkedPath(const std::string &path, bool followLast);

std::wstring toWide(const std::string &text);
std::string fromWide(const wchar_t *text, size_t length);
std::string fromWide(const std::wstring &text);

// Sets errno from the error of the last call of Windows.
void setErrnoFromLastError();

// Sets errno from an error of Windows and returns false.
bool fail(DWORD error);

// FileInfo of what GetFileInformationByHandle() says. 'tag' is that of a
// reparse point, 0 otherwise; 'name' decides the mode bits.
void describeFile(const BY_HANDLE_FILE_INFORMATION &data, DWORD tag,
                  const std::string &name, FileInfo &info);

} // namespace win32
} // namespace platform

#endif // OSXCROSS_COMMON_BASE_PLATFORM_WIN32_NATIVE_H
