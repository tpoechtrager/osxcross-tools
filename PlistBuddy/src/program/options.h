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

#ifndef OSXCROSS_PLISTBUDDY_PROGRAM_OPTIONS_H
#define OSXCROSS_PLISTBUDDY_PROGRAM_OPTIONS_H

#include <string>
#include <vector>

namespace program {

struct Options {
  Options() : help(false), version(false), xml(false), noLinks(false) {}

  bool help;    // -h
  bool version; // --version
  bool xml;     // -x
  bool noLinks; // -l
  std::vector<std::string> commands; // -c
  // The arguments that are no options: one file, or too many.
  std::vector<std::string> files;
};

// False without the value of -c.
bool parseOptions(const std::vector<std::string> &args, Options &options);

} // namespace program

#endif // OSXCROSS_PLISTBUDDY_PROGRAM_OPTIONS_H
