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
 *  exception for OpenSSL; see PlistBuddy/COPYING.                     *
 ***********************************************************************/

#include "program/options.h"

namespace program {

bool parseOptions(const std::vector<std::string> &args, Options &options) {
  options = Options();

  // Any other argument is a file name, also one that starts with "-".
  for (size_t i = 0; i < args.size(); ++i) {
    const std::string &arg = args[i];

    if (arg == "-h" || arg == "--help") {
      options.help = true;
    } else if (arg == "--version") {
      options.version = true;
    } else if (arg == "-x") {
      options.xml = true;
    } else if (arg == "-l") {
      options.noLinks = true;
    } else if (arg == "-c") {
      if (++i == args.size())
        return false;

      options.commands.push_back(args[i]);
    } else {
      options.files.push_back(arg);
    }
  }

  return true;
}

} // namespace program
