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


#ifndef OSXCROSS_XC_PROJECT_BUILD_EXEC_SWIFT_H
#define OSXCROSS_XC_PROJECT_BUILD_EXEC_SWIFT_H

// The step of plan/swift.h that xc-project-build does itself.

#include <string>
#include <vector>

namespace exec {

// builtin-swiftHeaderTool -arch <arch> <header>... -o <output>: the headers
// that swiftc wrote for each architecture in one file, in the form of Xcode
// 27.3 also for a single architecture. content receives the text for output.
// False with a message on failure.
bool mergeSwiftHeaders(const std::vector<std::string> &args,
                       std::string &output, std::string &content,
                       std::string &error);

} // namespace exec

#endif // OSXCROSS_XC_PROJECT_BUILD_EXEC_SWIFT_H
