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
 *  exception for OpenSSL; see ditto/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_DITTO_PROGRAM_OPTIONS_H
#define OSXCROSS_DITTO_PROGRAM_OPTIONS_H

// The command line of ditto, read as getopt_long() does it: options may
// follow the operands, long ones may be abbreviated.

#include <set>
#include <string>
#include <vector>

#include "copy/policy.h"
#include "filter/arch.h"

namespace program {

enum Mode { COPY, CREATE, EXTRACT };
enum Compression { NONE, GZIP, BZIP2 };

struct Options {
  Mode mode = COPY;
  bool pkzip = false;
  Compression compression = NONE;
  int verbosity = 0; // 1 for -v, 2 for -V
  bool oneFileSystem = false;
  bool keepParent = false;
  bool sequester = false;
  int level = 6; // of deflate
  std::vector<std::string> archs;
  std::string bom; // empty without --bom
  // What --arch and --bom name, filled before the work starts.
  std::vector<filter::Cpu> cpus;
  std::set<std::string> bomPaths;
  copy::Policy policy;
  std::vector<std::string> sources;
  std::string destination;
};

enum ParseResult {
  PARSED,
  PRINT_USAGE, // only the usage
  USAGE_ERROR, // the message and then the usage
  VALUE_ERROR  // only the message
};

// 'noRsrc' tells that DITTONORSRC is set in the environment. The message of
// an error is in 'error', without "ditto: " and a newline.
ParseResult parseOptions(const std::vector<std::string> &args, bool noRsrc,
                         Options &options, std::string &error);

// The text of the usage.
const char *getUsage();

} // namespace program

#endif // OSXCROSS_DITTO_PROGRAM_OPTIONS_H
