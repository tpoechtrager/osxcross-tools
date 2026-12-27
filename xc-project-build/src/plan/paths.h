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


#ifndef OSXCROSS_XC_PROJECT_BUILD_PLAN_PATHS_H
#define OSXCROSS_XC_PROJECT_BUILD_PLAN_PATHS_H

#include <string>

namespace plan {

// If path is dir or in it, by their spelling.
bool isIn(const std::string &path, const std::string &dir);

// The file name of path without its last suffix.
std::string getStem(const std::string &path);

} // namespace plan

#endif // OSXCROSS_XC_PROJECT_BUILD_PLAN_PATHS_H
