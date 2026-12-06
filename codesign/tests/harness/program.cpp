/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#include "harness/program.h"

#include <cstdlib>

#include "harness/fixtures.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace harness {

ut::RunResult runCodesign(const std::vector<std::string> &args,
                          const std::vector<std::string> &env) {
  std::vector<std::string> command(1, ut::executableDir() + "/codesign");
  command.insert(command.end(), args.begin(), args.end());

  std::vector<std::string> environment = {"PATH=/usr/bin:/bin",
                                          "HOME=" + ut::tmpDir()};

  // The sanitizers of the test build report through the same variables.
  for (const char *name : {"ASAN_OPTIONS", "UBSAN_OPTIONS"}) {
    if (const char *value = getenv(name))
      environment.push_back(std::string(name) + "=" + value);
  }

  environment.insert(environment.end(), env.begin(), env.end());
  return ut::runProcess(command, environment, std::string(), ut::tmpDir(),
                        6 * ut::DefaultTimeoutSeconds);
}

std::string copyMachO(const std::string &name, const std::string &as) {
  const std::string path = ut::tmpDir() + "/" + (as.empty() ? name : as);
  REQUIRE(ut::writeFile(path, util::toString(readMachO(name)), 0755));
  return path;
}

std::string copyDiskImage(const std::string &name, const std::string &as) {
  std::string content;
  const std::string path = ut::tmpDir() + "/" + (as.empty() ? name : as);

  if (!ut::readFile(dataPath("dmg/" + name), content))
    FAIL("cannot read the fixture dmg/" + name);

  REQUIRE(ut::writeFile(path, content, 0644));
  return path;
}

} // namespace harness
