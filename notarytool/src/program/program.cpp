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
#include "program/options.h"
#include "program/output.h"

namespace program {

namespace {

const char *const Usage =
    "usage: notarytool check [--json] [--strict] <path>...\n"
    "       notarytool --help | --version\n";

const char *const Help =
    "\n"
    "Checks programs, apps and directories for what Apple's notary service\n"
    "is known to refuse. It works without a Mac, an Apple account and a\n"
    "network, and sends nothing to Apple.\n"
    "\n"
    "  --json      print the result as JSON\n"
    "  --strict    count warnings as errors\n"
    "\n"
    "Exit status: 0 no known problem, 1 errors, 2 wrong arguments or files\n"
    "that cannot be read.\n";

} // unnamed namespace

int run(const std::vector<std::string> &args, std::ostream &out,
        std::ostream &err, const verify::RootPredicate &isAppleRoot) {
  Options options;
  std::string error;

  if (!parseOptions(args, options, error)) {
    if (!error.empty())
      err << "notarytool: " << error << "\n";

    err << Usage;
    return 2;
  }

  if (options.help) {
    out << Usage << Help;
    return 0;
  }

  if (options.version) {
    out << util::formatBuildInfo("notarytool");
    return 0;
  }

  distribution::Report report;

  for (const std::string &path : options.paths) {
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

} // namespace program
