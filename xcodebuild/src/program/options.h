/***********************************************************************
 *  OSXCross xcodebuild                                                *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xcodebuild/COPYING.                     *
 ***********************************************************************/


#ifndef OSXCROSS_XCODEBUILD_PROGRAM_OPTIONS_H
#define OSXCROSS_XCODEBUILD_PROGRAM_OPTIONS_H

// The command line of xcodebuild:
//
//   xcodebuild [-project P | -workspace W] [-scheme S | -target T... |
//              -alltargets] [-configuration C] [-sdk SDK] [-arch A]...
//              [-xcconfig F] [-derivedDataPath D] [NAME=value]...
//              [-list | -showBuildSettings] [-json] [-dry-run]
//              [action]...

#include <string>
#include <utility>
#include <vector>

namespace program {

struct Options {
  Options()
      : allTargets(false), list(false), json(false),
        showBuildSettings(false), dryRun(false), quiet(false),
        verbose(false), jobs(0) {}

  std::string project;
  std::string workspace;
  std::string scheme;
  std::vector<std::string> targets;
  bool allTargets;
  std::string configuration;
  std::string sdk;
  std::vector<std::string> archs;
  std::string xcconfig;
  std::string derivedDataPath;
  // NAME=value, in the order of the command line.
  std::vector<std::pair<std::string, std::string>> settings;
  std::vector<std::string> actions; // build, clean, ...
  bool list;
  bool json;
  bool showBuildSettings;
  bool dryRun;
  bool quiet;
  bool verbose;
  int jobs;
};

// Reads the arguments after the program name. On an error, returns false
// with a message such as "invalid option '-foo'".
bool parseOptions(const std::vector<std::string> &args, Options &options,
                  std::string &error);

} // namespace program

#endif // OSXCROSS_XCODEBUILD_PROGRAM_OPTIONS_H
