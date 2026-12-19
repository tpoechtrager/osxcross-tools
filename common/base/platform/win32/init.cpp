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

#include <cstdlib>
#include <vector>

#include <fcntl.h>
#include <io.h>
#include <shellapi.h>

namespace platform {

namespace {

// The arguments as UTF-8. They live until the program ends.
std::vector<std::string> &getStrings() {
  static std::vector<std::string> strings;
  return strings;
}

std::vector<char *> &getPointers() {
  static std::vector<char *> pointers;
  return pointers;
}

} // unnamed namespace

void initialize(int &argc, char **&argv) {
  // The files that the tools write to the standard streams are binary data
  // or text with '\n', never with "\r\n".
  _setmode(_fileno(stdin), _O_BINARY);
  _setmode(_fileno(stdout), _O_BINARY);
  _setmode(_fileno(stderr), _O_BINARY);
  SetConsoleOutputCP(CP_UTF8);
  SetConsoleCP(CP_UTF8);

  int count = 0;
  LPWSTR *wide = CommandLineToArgvW(GetCommandLineW(), &count);

  if (!wide)
    return;

  std::vector<std::string> &strings = getStrings();
  std::vector<char *> &pointers = getPointers();
  strings.reserve(static_cast<size_t>(count));

  for (int i = 0; i < count; ++i)
    strings.push_back(win32::fromWide(wide[i], wcslen(wide[i])));

  for (std::string &text : strings)
    pointers.push_back(&text[0]);

  pointers.push_back(nullptr);
  LocalFree(wide);
  argc = count;
  argv = pointers.data();
}

} // namespace platform
