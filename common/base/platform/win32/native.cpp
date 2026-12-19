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

#include "common/base/platform/win32/native.h"

#include <cerrno>
#include <vector>

#include "common/base/platform/windows-error.h"
#include "common/base/platform/windows-path.h"

namespace platform {
namespace win32 {

std::wstring toWide(const std::string &text) {
  const std::u16string wide = windows::utf8ToUtf16(text);
  return std::wstring(wide.begin(), wide.end());
}

std::string fromWide(const wchar_t *text, size_t length) {
  return windows::utf16ToUtf8(std::u16string(text, text + length));
}

std::string fromWide(const std::wstring &text) {
  return fromWide(text.data(), text.size());
}

std::wstring toNativePath(const std::string &path) {
  const std::string native = windows::toNativeSeparators(path);

  // Without the prefix, Windows rejects paths of 260 characters and more,
  // for a relative path with the current directory in front of it. A
  // shorter path is left as it is.
  const size_t base =
      windows::getRootLength(native) ? 0 : GetCurrentDirectoryW(0, nullptr);

  if (base + native.size() < MAX_PATH - 12)
    return toWide(native);

  const std::wstring wide = toWide(native);
  std::vector<wchar_t> full(wide.size() + 4096);
  const DWORD length = GetFullPathNameW(
      wide.c_str(), static_cast<DWORD>(full.size()), full.data(), nullptr);

  if (length == 0 || length >= full.size())
    return wide;

  const std::string absolute = fromWide(full.data(), length);
  return toWide(windows::addLongPathPrefix(absolute));
}

void setErrnoFromLastError() { errno = windows::getErrno(GetLastError()); }

bool fail(DWORD error) {
  errno = windows::getErrno(error);
  return false;
}

} // namespace win32
} // namespace platform
