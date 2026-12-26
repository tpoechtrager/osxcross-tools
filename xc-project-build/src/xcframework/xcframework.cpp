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

#include "xcframework/xcframework.h"

#include <string>
#include <vector>

namespace xcframework {

std::vector<std::string> splitPath(const std::string &path) {
  std::vector<std::string> parts;
  size_t start = 0;

  for (size_t end = path.find('/'); end != std::string::npos;
       end = path.find('/', start)) {
    parts.push_back(path.substr(start, end - start));
    start = end + 1;
  }

  parts.push_back(path.substr(start));
  return parts;
}

} // namespace xcframework
