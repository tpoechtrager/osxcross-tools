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

// Questions to the compiler and linker that a link uses. They are only asked
// for a build: they start programs that the project may name. Answers are kept
// for the life of the process.

#include <string>
#include <vector>

namespace plan {

// What starts the compiler as the link does: the command with the arguments
// that select the toolchain and the linker, its directory and environment.
struct LinkQuery {
  std::vector<std::string> command;
  std::string dir;
  std::vector<std::string> environment; // NAME=value
};

// The library of compiler-rt with this name, such as
// libclang_rt.asan_osx_dynamic.dylib: that of -print-file-name, or the one in
// lib/darwin of the resource directory, where Clang older than 23 does not
// look. Empty if the compiler has none. error says why if it cannot start.
std::string findRuntimeLibrary(const LinkQuery &link, const std::string &name,
                               std::string &error);

// Whether the linker does not take the option, such as
// -add_mergeable_debug_hook for ld64. False, with error, if the compiler
// cannot start.
bool rejectsLinkerOption(const LinkQuery &link, const std::string &option,
                         std::string &error);

// Whether the linker cannot write an object file, as ld64.lld, which only
// warns about -r and links an executable. False, with error, if the compiler
// cannot start.
bool rejectsObjectLinking(const LinkQuery &link, std::string &error);

// True if the file is Mach-O and has all of these architectures.
bool hasArchitectures(const std::string &path,
                      const std::vector<std::string> &archs);

} // namespace plan

#endif // OSXCROSS_XC_PROJECT_BUILD_PLAN_COMPILER_QUERY_H
