/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/


#include "plan/paths.h"

#include "common/base/util/file.h"
#include "common/base/util/text.h"

namespace plan {

bool isIn(const std::string &path, const std::string &dir) {
  return path == dir || util::startsWith(path, dir == "/" ? dir : dir + "/");
}

std::string getStem(const std::string &path) {
  const std::string name = util::getBaseName(path);
  return name.substr(0, name.rfind('.'));
}

} // namespace plan
