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

#ifndef OSXCROSS_XC_PROJECT_BUILD_PLAN_STUB_H
#define OSXCROSS_XC_PROJECT_BUILD_PLAN_STUB_H

// Products whose program is not linked from sources but is a program of
// Apple's from Xcode or the SDK, such as that of a watch app of watchOS 2.

#include <string>
#include <vector>

#include "settings/table.h"

namespace plan {

// Checks the program that 'setting' names for a product with these
// architectures, and gives its path. 'extract' is true if it has more
// architectures than the product, which lipo then takes out. False with a
// message if it is missing, lacks an architecture or is for another platform.
bool readStubProgram(const settings::Table &table, const std::string &setting,
                     const std::vector<std::string> &archs, std::string &path,
                     bool &extract, std::string &error);

} // namespace plan

#endif // OSXCROSS_XC_PROJECT_BUILD_PLAN_STUB_H
