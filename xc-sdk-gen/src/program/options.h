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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#ifndef XC_SDK_GEN_PROGRAM_OPTIONS_H
#define XC_SDK_GEN_PROGRAM_OPTIONS_H

// The command line of xc-sdk-gen.

#include <string>
#include <vector>

#include "extract/run.h"

namespace program {

struct Options {
  Options() : help(false), version(false) {}

  extract::RunOptions run;
  std::vector<std::string> inputs;
  bool help;
  bool version;
};

// Reads the arguments (without the program name). Returns false with a
// message for a usage error. Without an input it is an error, unless
// 'searchInstalled' says that the program finds an installation itself.
bool parseOptions(const std::vector<std::string> &args, Options &options,
                  std::string &error, bool searchInstalled = false);

// The text of --help.
std::string usage();

} // namespace program

#endif // XC_SDK_GEN_PROGRAM_OPTIONS_H
