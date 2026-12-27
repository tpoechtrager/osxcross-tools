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

// walkTree() and the functions on its files for Windows: not supported.

#include "common/base/platform/tree.h"

#include <cerrno>

namespace platform {

bool walkTree(const std::string &root, TreeVisitor &, std::string &error) {
  error = root + ": reading a directory tree is not supported on Windows";
  return false;
}

bool getTreeEntry(const std::string &, bool, TreeEntry &) {
  errno = ENOSYS;
  return false;
}

bool openFileBelow(const std::string &, const std::string &, FileReader &) {
  errno = ENOSYS;
  return false;
}

bool getFileInfoBelow(const std::string &, const std::string &, FileInfo &) {
  errno = ENOSYS;
  return false;
}

} // namespace platform
