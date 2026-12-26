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

#include "program/program.h"

#include "common/base/util/build-info.h"
#include "common/codesign/distribution/check.h"
#include "program/commands.h"
#include "program/help.h"
#include "program/options.h"
#include "program/output.h"

namespace program {

namespace {

int runCheck(const Options &options, const verify::RootPredicate &isAppleRoot,
             std::ostream &out, std::ostream &err) {
  distribution::Report report;
  std::string error;

  for (const std::string &path : options.operands) {
    const size_t code = report.codeFiles;

    if (!distribution::check(path, report, error, isAppleRoot)) {
      err << "notarytool: " << error << "\n";
      return 2;
    }

    // An archive or an empty directory must not look like good software.
    if (report.codeFiles == code) {
      err << "notarytool: " << path
          << ": no Mach-O program, library or bundle found. Unpack archives, "
             "disk images and packages first.\n";
      return 2;
    }
  }

  if (options.json)
    printJSON(report, options.strict, out);
  else
    printText(report, options.strict, out);

  return isAccepted(report, options.strict) ? 0 : 1;
}

} // unnamed namespace

int run(const std::vector<std::string> &args, std::ostream &out,
        std::ostream &err, const Environment &environment) {
  Options options;
  std::string error;

  if (!parseOptions(args, options, error)) {
    err << "notarytool: " << error << "\n";
    printUsage(options.command, err);
    return options.command == "check" ? 2 : ExitUsage;
  }

  if (options.help) {
    printHelp(options.command, out);
    return 0;
  }

  if (options.version) {
    out << util::formatBuildInfo("notarytool");
    return 0;
  }

  if (options.command == "check")
    return runCheck(options, environment.isAppleRoot, out, err);

  service::Clock systemClock;
  return runServiceCommand(options,
                           environment.clock ? *environment.clock
                                             : systemClock,
                           environment.isTerminal, out, err);
}

} // namespace program
