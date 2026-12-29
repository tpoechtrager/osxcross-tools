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
 *  exception for OpenSSL; see ditto/COPYING.                         *
 ***********************************************************************/

#include "program/console.h"

#include "common/base/platform/platform.h"
#include "common/base/util/text.h"

namespace program {

void Console::error(const std::string &message) {
  warning(message);
  failed = true;
}

void Console::error(const std::string &path, const std::string &reason) {
  error(path + ": " + reason);
}

void Console::systemError(const std::string &path, int errorNumber) {
  error(path, platform::getErrorMessage(errorNumber));
}

// The names in archives and trees must not control the terminal.
void Console::warning(const std::string &message) {
  err << "ditto: " << util::escape(message) << '\n';
}

void Console::warnOnce(const std::string &key, const std::string &message) {
  if (warned.insert(key).second)
    warning(message);
}

void Console::progress(int level, const std::string &line) {
  if (verbosity >= level)
    err << util::escape(line) << '\n';
}

std::string showPath(const std::string &path) {
  return !path.empty() && path[0] == '/' ? path : "./" + path;
}

} // namespace program
