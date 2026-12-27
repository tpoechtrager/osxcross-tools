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

#include <cstdint>
#include <string>
#include <vector>

namespace program {

enum OutputFormat { NORMAL, JSON, PLIST };

struct Options {
  Options()
      : help(false), version(false), json(false), strict(false),
        verbose(false), format(NORMAL), progress(true),
        timeoutSeconds(0), wait(false), checksFile(true), accelerates(true) {}

  bool help; // of 'command' if there is one
  bool version;
  std::string command;
  std::vector<std::string> operands;

  // check
  bool json;
  bool strict; // warnings count as errors

  // The commands that contact Apple. The key options are empty if they were
  // not given.
  std::string key;
  std::string keyID;
  std::string issuer;
  bool verbose;
  OutputFormat format;
  bool progress;

  // submit and wait: 0 for no limit
  int64_t timeoutSeconds;

  // submit
  bool wait;
  std::string webhook;
  bool checksFile;
  bool accelerates; // the upload, with S3 Transfer Acceleration
};

// Fills in the login from the environment, but only if the command line has
// nothing of it: a mixture would hardly be what the user wants. The values have
// to be valid as those of the options. 'error' never has a value.
bool readLoginVariables(Options &options, std::string &error);

// Reads the arguments. On failure 'error' has the reason. It never has the
// value of an option that may be a secret.
bool parseOptions(const std::vector<std::string> &args, Options &options,
                  std::string &error);

} // namespace program

#endif // OSXCROSS_NOTARYTOOL_PROGRAM_OPTIONS_H
