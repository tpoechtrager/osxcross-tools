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
 *  exception for OpenSSL; see plutil/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_PLUTIL_PROGRAM_OPTIONS_H
#define OSXCROSS_PLUTIL_PROGRAM_OPTIONS_H

#include <string>
#include <vector>

namespace program {

enum Command {
  LINT, CONVERT, INSERT, REPLACE, REMOVE, EXTRACT, TYPE, CREATE, PRINT, HELP,
  VERSION
};

struct Options {
  Options()
      : command(LINT), silent(false), readable(false), noNewline(false),
        append(false), header(false), hasOutput(false), hasExtension(false),
        hasExpect(false) {}

  Command command;
  std::string keyPath; // INSERT, REPLACE, REMOVE, EXTRACT, TYPE
  std::string format;  // CONVERT, EXTRACT, CREATE
  std::string type;    // INSERT and REPLACE: "-string" and so on
  std::string value;
  bool silent;
  bool readable;
  bool noNewline;
  bool append;
  bool header;
  bool hasOutput;
  bool hasExtension;
  bool hasExpect;
  std::string output;
  std::string extension;
  std::string expect;
  std::vector<std::string> files;
};

// The command comes first, then options and files in any order. False with
// the message of Apple's tool.
bool parseOptions(const std::vector<std::string> &args, Options &options,
                  std::string &error);

} // namespace program

#endif // OSXCROSS_PLUTIL_PROGRAM_OPTIONS_H
