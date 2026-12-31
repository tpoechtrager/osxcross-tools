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

#include "common/base/platform/sandbox.h"

namespace platform {

bool runInSandbox(const std::vector<std::string> &, const Sandbox &,
                  int &, std::string &error) {
  return isSandboxAvailable(error);
}

bool isSandboxAvailable(std::string &error) {
  error = "running programs is not supported on Windows";
  return false;
}

} // namespace platform
