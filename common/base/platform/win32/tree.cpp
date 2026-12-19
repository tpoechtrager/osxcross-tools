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

// walkTree() for Windows: not supported.

#include "common/base/platform/tree.h"

namespace platform {

bool walkTree(const std::string &root, TreeVisitor &, std::string &error) {
  error = root + ": reading a directory tree is not supported on Windows";
  return false;
}

} // namespace platform
