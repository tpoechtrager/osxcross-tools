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

#include "common/base/platform/windows-path.h"

namespace platform {

std::string normalizePath(const std::string &path) {
  return windows::normalizePath(path);
}

bool isAbsolutePath(const std::string &path) {
  return windows::isAbsolutePath(path);
}

size_t getRootLength(const std::string &path) {
  return windows::getRootLength(path);
}

} // namespace platform
