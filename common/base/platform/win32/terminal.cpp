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

#include <cstdio>
#include <vector>

namespace platform {

namespace {

// The console mode to restore if Ctrl-C ends the program during the prompt.
HANDLE inputHandle = INVALID_HANDLE_VALUE;
DWORD savedMode = 0;

BOOL WINAPI restoreMode(DWORD) {
  SetConsoleMode(inputHandle, savedMode);
  // The default handler ends the program.
  return FALSE;
}

HANDLE getStream(int stream) {
  return GetStdHandle(stream == 0 ? STD_INPUT_HANDLE
                                  : stream == 1 ? STD_OUTPUT_HANDLE
                                                : STD_ERROR_HANDLE);
}

} // unnamed namespace

bool isTerminal(int stream) {
  DWORD mode = 0;
  const HANDLE handle = getStream(stream);
  return handle != INVALID_HANDLE_VALUE && handle != nullptr &&
         GetConsoleMode(handle, &mode);
}

bool enableAnsiSequences(int stream) {
  if (!isTerminal(stream))
    return false;

  const HANDLE handle = getStream(stream);
  DWORD mode = 0;

  if (!GetConsoleMode(handle, &mode))
    return false;

  // Without this flag the console prints the escape characters.
  const DWORD flag = 0x0004; // ENABLE_VIRTUAL_TERMINAL_PROCESSING
  return (mode & flag) != 0 || SetConsoleMode(handle, mode | flag) != 0;
}

bool readPassword(const std::string &prompt, std::string &password) {
  if (!isTerminal(0) || !isTerminal(2))
    return false;

  inputHandle = getStream(0);

  if (!GetConsoleMode(inputHandle, &savedMode))
    return false;

  SetConsoleCtrlHandler(restoreMode, TRUE);
  SetConsoleMode(inputHandle,
                 savedMode & ~static_cast<DWORD>(ENABLE_ECHO_INPUT));
  fputs(prompt.c_str(), stderr);
  fflush(stderr);

  std::wstring line;
  bool complete = false;

  for (;;) {
    wchar_t c = 0;
    DWORD count = 0;

    if (!ReadConsoleW(inputHandle, &c, 1, &count, nullptr) || count == 0)
      break;

    if (c == L'\n') {
      complete = true;
      break;
    }

    line += c;
  }

  SetConsoleMode(inputHandle, savedMode);
  SetConsoleCtrlHandler(restoreMode, FALSE);
  fputs("\n", stderr);

  while (!line.empty() && line.back() == L'\r')
    line.pop_back();

  if (!complete)
    return false;

  password = win32::fromWide(line);
  return true;
}

} // namespace platform
