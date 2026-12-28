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

// A warning line for each library of the Swift runtime that the linked
// Mach-O file at path loads through @rpath: such a library has to come with
// the product on systems that do not have it, and it is not embedded. Empty
// if there is none, also for a file that is not Mach-O.
std::string getSwiftRuntimeWarnings(const std::string &path);

// An error line for each module whose macros a failed swiftc could not expand
// for lack of a plugin, from its output. swiftc does not say where a plugin
// comes from.
std::string getMissingMacroErrors(const std::string &output);

} // namespace exec

#endif // OSXCROSS_XC_PROJECT_BUILD_EXEC_SWIFT_H
