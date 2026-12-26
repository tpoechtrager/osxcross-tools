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
 *  exception for OpenSSL; see xc-unpack/COPYING.                      *
 ***********************************************************************/

#ifndef XC_UNPACK_PROGRAM_OPTIONS_H
#define XC_UNPACK_PROGRAM_OPTIONS_H

#include <string>
#include <vector>

#include "detect/detect.h"
#include "handler/handler.h"

namespace program {

struct Options {
  Options()
      : help(false), version(false), verbose(false), forced(false),
        format(detect::XAR) {}

  bool help;
  bool version;
  bool verbose;
  std::string command; // info, ls, cat, dump, bench or rsrc
  std::string file;
  handler::Request request;
  bool forced; // --format
  detect::Format format;
};

// Reads the arguments after the program name. False, with a message that
// starts with a lower case letter, if they are wrong.
bool parseOptions(const std::vector<std::string> &args, Options &options,
                  std::string &error);

// The text of --help.
std::string usage();

} // namespace program

#endif // XC_UNPACK_PROGRAM_OPTIONS_H
