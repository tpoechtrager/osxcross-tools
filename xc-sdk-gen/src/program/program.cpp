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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#include "program/program.h"

#include <iostream>

#include "common/base/platform/platform.h"
#include "common/base/util/build-info.h"
#include "common/crypto/crypto.h"
#include "program/options.h"

namespace program {

int run(const std::vector<std::string> &args) {
  const bool terminal = platform::isTerminal(2);
  const extract::SearchLocations locations = extract::SearchLocations::system();
  return run(args, terminal, terminal && platform::enableAnsiSequences(2),
             platform::isMacOS() ? &locations : nullptr);
}

int run(const std::vector<std::string> &args, bool progressLine, bool ansi) {
  return run(args, progressLine, ansi, nullptr);
}

int run(const std::vector<std::string> &args, bool progressLine, bool ansi,
        const extract::SearchLocations *search) {
  crypto::setProgramName("xc-sdk-gen");
  Options options;
  std::string error;

  if (!parseOptions(args, options, error, search != nullptr)) {
    std::cerr << "xc-sdk-gen: " << error << "\n"
              << "Try 'xc-sdk-gen --help' for more information.\n";
    return 2;
  }

  if (options.help) {
    std::cout << usage();
    return 0;
  }

  if (options.version) {
    std::cout << util::formatBuildInfo("xc-sdk-gen");
    return 0;
  }

  extract::Reporter report(std::cerr, options.run.verbosity, progressLine,
                           ansi);

  std::vector<std::string> inputs = options.inputs;

  // Without an input the installed Xcode is taken.
  if (inputs.empty()) {
    extract::Found found;

    if (!extract::findInstalled(*search, found, error)) {
      std::cerr << "xc-sdk-gen: " << error << "\n";
      return 1;
    }

    extract::reportFound(found, report);
    inputs.push_back(platform::normalizePath(found.chosen.path));
  }

  for (const std::string &input : inputs) {
    if (!extract::processInput(platform::normalizePath(input), options.run,
                               std::cout, report, error)) {
      report.endProgress();
      std::cerr << "xc-sdk-gen: " << error << "\n";
      return 1;
    }
  }

  return 0;
}

} // namespace program
