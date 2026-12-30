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
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#include "output/names.h"

#include "common/base/util/file.h"

namespace output {

bool isFileName(const std::string &name) {
  return !name.empty() && name[0] != '.' &&
         name.find_first_of(std::string("/\\\0", 3)) == std::string::npos;
}

std::string getStem(const std::string &path) {
  const std::string name = util::getBaseName(path);
  const size_t dot = name.rfind('.');
  return dot == std::string::npos || !dot ? name : name.substr(0, dot);
}

} // namespace output
