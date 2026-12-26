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

#include "program/options.h"

namespace program {

namespace {

// Commands of Apple's notarytool.
bool isAppleCommand(const std::string &command) {
  for (const char *name : {"submit", "wait", "info", "log", "history",
                           "store-credentials"}) {
    if (command == name)
      return true;
  }

  return false;
}

} // unnamed namespace

bool parseOptions(const std::vector<std::string> &args, Options &options,
                  std::string &error) {
  bool operands = false; // after "--"

  for (const std::string &arg : args) {
    if (operands || arg.empty() || arg[0] != '-') {
      if (!options.command.empty()) {
        options.paths.push_back(arg);
      } else if (arg == "check") {
        options.command = arg;
      } else if (isAppleCommand(arg)) {
        error = "'" + arg + "' is not supported: this program does not "
                "contact Apple's notary service. 'check' examines files on "
                "this computer.";
        return false;
      } else {
        error = "unknown command '" + arg + "'";
        return false;
      }
    } else if (arg == "--") {
      operands = true;
    } else if (arg == "--help" || arg == "-h") {
      options.help = true;
      return true;
    } else if (arg == "--version") {
      options.version = true;
      return true;
    } else if (arg == "--json") {
      options.json = true;
    } else if (arg == "--strict") {
      options.strict = true;
    } else {
      error = "unknown option '" + arg + "'";
      return false;
    }
  }

  return !options.command.empty() && !options.paths.empty();
}

} // namespace program
