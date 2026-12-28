/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/

#ifndef OSXCROSS_XC_PROJECT_BUILD_PACKAGE_SWIFTPM_H
#define OSXCROSS_XC_PROJECT_BUILD_PACKAGE_SWIFTPM_H

// Running 'swift package' of the toolchain that xcrun finds. Evaluating a
// Package.swift runs code of the package. It runs in a sandbox: that of
// SwiftPM on macOS, that of manifest-sandbox.h elsewhere.

#include <string>
#include <vector>

namespace package {

class SwiftPM {
public:
  // Finds 'swift': next to the program that SWIFT_EXEC names, else with
  // xcrun. False if there is none.
  bool find(const std::string &swiftExec);

  // Runs manifests in a sandbox, for which dir gets files, or without one. To
  // be called before run(). False with a message, also if this system has no
  // sandbox.
  bool setSandbox(bool enabled, const std::string &dir, std::string &error);

  // Runs 'swift package <args>' on the package in dir. output gets standard
  // output and standard error. False if it fails.
  bool run(const std::string &dir, const std::vector<std::string> &args,
           std::string &output) const;

private:
  std::string swift;
  std::vector<std::string> environment;
  std::vector<std::string> options;
};

} // namespace package

#endif // OSXCROSS_XC_PROJECT_BUILD_PACKAGE_SWIFTPM_H
