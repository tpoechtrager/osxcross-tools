/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-or-later                          *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  as published by the Free Software Foundation; either version 2     *
 *  or (at your option) any later version; see macho-run/COPYING.      *
 ***********************************************************************/

#ifndef OSXCROSS_MACHO_RUN_CORE_PROGRAM_INFO_H
#define OSXCROSS_MACHO_RUN_CORE_PROGRAM_INFO_H

#include <cstdint>
#include <string>

// What is known about the running program.
struct ProgramInfo {
  // wall clock time (seconds) at which the program started
  double startedAt = 0;
  // wall clock time (seconds) at which the host timer ends the process
  double watchdogAt = 0;
  // For the debugger: the C library image of a dyld-linked program, the image
  // of a static one (path, mach header), and the CPU type and subtype of the
  // program.
  std::string libPath;
  uint64_t libHeader = 0;
  uint32_t cpuType = 0, cpuSubtype = 0;
  // The absolute path of the program as it was started, for
  // _NSGetExecutablePath.
  std::string executablePath;
};

#endif // OSXCROSS_MACHO_RUN_CORE_PROGRAM_INFO_H
