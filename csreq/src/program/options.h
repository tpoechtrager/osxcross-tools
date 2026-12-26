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
 *  exception for OpenSSL; see csreq/COPYING.                          *
 ***********************************************************************/

#ifndef OSXCROSS_CSREQ_PROGRAM_OPTIONS_H
#define OSXCROSS_CSREQ_PROGRAM_OPTIONS_H

#include <string>
#include <vector>

namespace program {

struct Options {
  Options()
      : hasRequirement(false), text(false), hasBinary(false), verbose(0),
        version(false) {}

  std::string requirement; // the argument of -r
  bool hasRequirement;
  bool text;          // -t
  std::string binary; // the path of -b
  bool hasBinary;
  int verbose;
  bool version;
};

// Reads the arguments as getopt_long() of Apple's csreq does: long options may
// be abbreviated, the last -r and -b win, and operands are ignored. On failure
// 'error' is the message of getopt_long() or empty.
bool parseOptions(const std::vector<std::string> &args, Options &options,
                  std::string &error);

} // namespace program

#endif // OSXCROSS_CSREQ_PROGRAM_OPTIONS_H
