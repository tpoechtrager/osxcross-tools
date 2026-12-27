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


#ifndef OSXCROSS_XC_PROJECT_BUILD_PLAN_COMPILER_QUERY_H
#define OSXCROSS_XC_PROJECT_BUILD_PLAN_COMPILER_QUERY_H

// Questions to the compiler and linker that a build uses. Answers are kept
// for the life of the process.

#include <string>
#include <vector>

namespace plan {

// The library of compiler-rt with this name, such as
// libclang_rt.asan_osx_dynamic.dylib. compiler is a command that starts the
// compiler. The library is that of -print-file-name, or the one in lib/darwin
// of the resource directory, where Clang older than 23 does not look. Empty if
// the compiler has none.
std::string findRuntimeLibrary(const std::vector<std::string> &compiler,
                               const std::string &name);

// Whether the linker of this link does not take the option, such as
// -add_mergeable_debug_hook for ld64. link is a command that starts the link,
// with the target and everything that selects the linker. False if the linker
// takes it or cannot be asked.
bool rejectsLinkerOption(const std::vector<std::string> &link,
                         const std::string &option);

} // namespace plan

#endif // OSXCROSS_XC_PROJECT_BUILD_PLAN_COMPILER_QUERY_H
