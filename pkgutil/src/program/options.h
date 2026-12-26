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
 *  exception for OpenSSL; see pkgutil/COPYING.                        *
 ***********************************************************************/

#ifndef PKGUTIL_PROGRAM_OPTIONS_H
#define PKGUTIL_PROGRAM_OPTIONS_H

// The command line of pkgutil, as the usage of Apple's pkgutil on macOS 26
// lists it. Options may be abbreviated as getopt_long() does.

#include <string>
#include <vector>

namespace program {

struct Command {
  // The long name without the dashes, such as "check-signature" or "expand".
  std::string name;
  // One or two paths, none for some commands of the receipt database.
  std::vector<std::string> operands;
};

struct Options {
  Options() : help(false), version(false) {}

  bool help; // --help or -h; the arguments after it are not read
  bool version; // --version, likewise
  // In the order of the command line; all of them run.
  std::vector<Command> commands;
};

// The usage text of Apple's pkgutil, written to the error stream.
extern const char *const Usage;

// Reads the arguments. False, with the message of Apple's pkgutil without
// "pkgutil: " in 'error' (empty to show only the usage).
bool parseOptions(const std::vector<std::string> &args, Options &options,
                  std::string &error);

// True for the commands of the receipt database, which need an installed
// macOS.
bool isReceiptCommand(const std::string &command);

} // namespace program

#endif // PKGUTIL_PROGRAM_OPTIONS_H
