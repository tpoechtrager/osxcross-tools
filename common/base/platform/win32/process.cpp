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

#include "common/base/platform/process.h"

namespace platform {

bool captureOutput(const std::vector<std::string> &, std::string &output,
                   int &exitCode) {
  output.clear();
  exitCode = -1;
  return false;
}

bool startProcess(const std::vector<std::string> &, const std::string &,
                  const std::vector<std::string> &, Process &,
                  std::string &error) {
  error = "running programs is not supported on Windows";
  return false;
}

// Nothing can have been started.
size_t waitForAny(const std::vector<Process *> &) {
  return 0;
}

} // namespace platform
