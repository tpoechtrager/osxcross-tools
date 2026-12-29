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


#ifndef OSXCROSS_XC_PROJECT_BUILD_PROGRAM_LIST_H
#define OSXCROSS_XC_PROJECT_BUILD_PROGRAM_LIST_H

// The output of -list and -list -json.

#include <string>

#include "project/container.h"

namespace program {

// "Information about project ..." or "... workspace ...", as text.
std::string formatList(const project::Container &container);

std::string formatListJSON(const project::Container &container);

// The answer of -showTestPlans, as text and with -json.
std::string formatTestPlans(const project::Scheme &scheme);
std::string formatTestPlansJSON(const project::Scheme &scheme);

} // namespace program

#endif // OSXCROSS_XC_PROJECT_BUILD_PROGRAM_LIST_H
