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

#include "common/base/platform/platform.h"
#include "common/base/platform/win32/native.h"

#include <cstring>
#include <vector>

#include <bcrypt.h>

#include "common/base/platform/windows-error.h"
#include "common/base/platform/windows-path.h"

namespace platform {

bool isMacOS() {
  return false;
}

bool getEnvironment(const std::string &name, std::string &value) {
  const std::wstring wideName = win32::toWide(name);
  std::vector<wchar_t> buffer(256);

  for (;;) {
    SetLastError(ERROR_SUCCESS);
    const DWORD length = GetEnvironmentVariableW(
        wideName.c_str(), buffer.data(), static_cast<DWORD>(buffer.size()));

    if (length == 0) {
      // An empty value also returns 0, without an error.
      if (GetLastError() == ERROR_ENVVAR_NOT_FOUND)
        return false;

      value.clear();
      return true;
    }

    if (length < buffer.size()) {
      value = win32::fromWide(buffer.data(), length);
      return true;
    }

    buffer.resize(length + 1);
  }
}

std::string getConfigDirectory() {
  std::string value;

  if (getEnvironment("XDG_CONFIG_HOME", value)) {
    value = normalizePath(value);

    if (isAbsolutePath(value))
      return value;
  }

  if (getEnvironment("APPDATA", value) && !value.empty())
    return normalizePath(value);

  return std::string();
}

bool getLocalTime(int64_t seconds, LocalTime &time) {
  // FILETIME counts 100 ns from 1601-01-01. FileTimeToSystemTime() refuses
  // 2^63 and above; the check comes first so the product cannot wrap.
  const uint64_t offset = 11644473600ULL;
  const uint64_t perSecond = 10000000ULL;

  if (seconds < 0 || static_cast<uint64_t>(seconds) >
                         0x8000000000000000ULL / perSecond - offset)
    return false;

  const uint64_t ticks = (static_cast<uint64_t>(seconds) + offset) * perSecond;
  FILETIME fileTime;
  fileTime.dwLowDateTime = static_cast<DWORD>(ticks & 0xffffffffu);
  fileTime.dwHighDateTime = static_cast<DWORD>(ticks >> 32);
  SYSTEMTIME utc, local;

  if (!FileTimeToSystemTime(&fileTime, &utc) ||
      !SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local))
    return false;

  time.year = local.wYear;
  time.month = local.wMonth;
  time.day = local.wDay;
  time.hour = local.wHour;
  time.minute = local.wMinute;
  time.second = local.wSecond;
  return true;
}

uint32_t getUserId() { return 0; }
uint32_t getGroupId() { return 0; }

bool getRandomBytes(uint8_t *data, size_t size) {
  return BCryptGenRandom(nullptr, data, static_cast<ULONG>(size),
                         BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
}

std::string getErrorMessage(int error) {
  const std::string text = windows::getErrorText(error);
  return text.empty() ? strerror(error) : text;
}

} // namespace platform
