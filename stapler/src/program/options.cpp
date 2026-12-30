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

#include "program/options.h"

namespace program {

bool parseOptions(const std::vector<std::string> &args, Options &options) {
  if (args.size() == 1 && args[0] == "--version") {
    options.command = Options::COMMAND_VERSION;
    return true;
  }

  if (args.empty())
    return false;

  if (args[0] == "staple")
    options.command = Options::COMMAND_STAPLE;
  else if (args[0] == "validate")
    options.command = Options::COMMAND_VALIDATE;
  else
    return false;

  bool hasPath = false;

  for (size_t i = 1; i < args.size(); ++i) {
    const std::string &arg = args[i];

    if (arg == "-q") {
      options.quiet = true;
    } else if (arg == "-v") {
      options.verbose = true;
    } else if (arg == "--ticket" &&
               options.command == Options::COMMAND_STAPLE &&
               !options.hasTicket && i + 1 < args.size()) {
      options.hasTicket = true;
      options.ticket = args[++i];
    } else if (hasPath || arg.empty() || arg[0] == '-') {
      // Apple's stapler takes the last of several paths without a word.
      return false;
    } else {
      hasPath = true;
      options.path = arg;
    }
  }

  // -v wins over -q.
  if (options.verbose)
    options.quiet = false;

  return hasPath;
}

} // namespace program
