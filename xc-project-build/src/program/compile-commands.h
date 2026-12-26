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



#ifndef OSXCROSS_XC_PROJECT_BUILD_PROGRAM_COMPILE_COMMANDS_H
#define OSXCROSS_XC_PROJECT_BUILD_PROGRAM_COMPILE_COMMANDS_H

// -compileCommands <file> (extension): the compile commands of the build as
// a JSON compilation database (compile_commands.json), for clangd and other
// tools.

#include <string>
#include <vector>

#include "common/base/plist/plist.h"
#include "exec/executor.h"

namespace program {

class CompileCommands {
public:
  CompileCommands() : entries(plist::makeArray()) {}

  // Adds one entry for each compile step of the targets, so one for each
  // file and architecture. The files that the plan writes itself (header
  // maps, overlay, generated sources) are written, because the commands
  // name them.
  bool add(const std::vector<exec::Target> &targets, std::string &error);

  // Writes all entries so far.
  bool write(const std::string &path, std::string &error) const;

private:
  plist::Value entries;
};

} // namespace program

#endif // OSXCROSS_XC_PROJECT_BUILD_PROGRAM_COMPILE_COMMANDS_H
