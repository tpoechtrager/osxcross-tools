/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see stapler/COPYING.                        *
 ***********************************************************************/

#ifndef OSXCROSS_STAPLER_PROGRAM_OPTIONS_H
#define OSXCROSS_STAPLER_PROGRAM_OPTIONS_H

// The command line of stapler.

#include <string>
#include <vector>

namespace program {

struct Options {
  Options() : command(COMMAND_VALIDATE), quiet(false), verbose(false),
              hasTicket(false) {}

  enum Command { COMMAND_STAPLE, COMMAND_VALIDATE, COMMAND_VERSION };

  Command command;
  bool quiet;
  bool verbose;
  bool hasTicket; // --ticket (extension)
  std::string ticket;
  std::string path;
};

// False for a command line that the usage text answers.
bool parseOptions(const std::vector<std::string> &args, Options &options);

} // namespace program

#endif // OSXCROSS_STAPLER_PROGRAM_OPTIONS_H
