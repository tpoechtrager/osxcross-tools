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

#include "harness/tarcheck.h"

#include "common/tests/harness/python.h"
#include "test-framework/files.h"
#include "test-framework/process.h"

namespace harness {

bool checkTar(const std::string &tarball, const std::string &expectation,
              std::string &problems, const std::string &attributes) {
  std::vector<std::string> command = {
      requirePython(), "-I", ut::sourceDir() + "/tests/scripts/check-tar.py",
      tarball, expectation};

  if (!attributes.empty())
    command.push_back(attributes);

  const ut::RunResult result = ut::runProcess(
      command, {"PATH=/usr/bin:/bin", "HOME=" + ut::tmpDir()}, std::string(),
      ut::tmpDir(), 10 * ut::DefaultTimeoutSeconds);
  problems = result.out + result.err;
  return result.exitCode == 0;
}

bool compareTreeTar(const std::string &tarball, const std::string &name,
                    const std::string &source,
                    const std::vector<std::string> &options,
                    std::string &problems) {
  std::vector<std::string> command = {
      requirePython(), "-I",
      ut::sourceDir() + "/tests/scripts/compare-tree-tar.py", tarball, name,
      source};
  command.insert(command.end(), options.begin(), options.end());
  const ut::RunResult result = ut::runProcess(
      command, {"PATH=/usr/bin:/bin", "HOME=" + ut::tmpDir()}, std::string(),
      ut::tmpDir(), 10 * ut::DefaultTimeoutSeconds);
  problems = result.out + result.err;
  return result.exitCode == 0;
}

} // namespace harness
