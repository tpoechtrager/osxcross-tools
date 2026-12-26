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
 *  exception for OpenSSL; see notarytool/COPYING.                     *
 ***********************************************************************/

#ifndef OSXCROSS_NOTARYTOOL_PROGRAM_OPTIONS_H
#define OSXCROSS_NOTARYTOOL_PROGRAM_OPTIONS_H

#include <string>
#include <vector>

namespace program {

struct Options {
  Options() : help(false), version(false), json(false), strict(false) {}

  bool help;
  bool version;
  std::string command; // "check"
  bool json;
  bool strict; // warnings count as errors
  std::vector<std::string> paths;
};

// Reads the arguments. On failure 'error' has the reason, or is empty for
// missing arguments.
bool parseOptions(const std::vector<std::string> &args, Options &options,
                  std::string &error);

} // namespace program

#endif // OSXCROSS_NOTARYTOOL_PROGRAM_OPTIONS_H
