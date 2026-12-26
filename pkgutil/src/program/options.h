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

struct Options {
  Options()
      : help(false), version(false), hasCommand(false), arguments(0) {}

  bool help; // --help or -h; the arguments after it are not read
  bool version; // --version, likewise
  bool hasCommand;
  // The command as its long name without the dashes, such as
  // "check-signature" or "expand".
  std::string command;
  // The operands of the command: one or two paths.
  std::vector<std::string> operands;
  size_t arguments;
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
