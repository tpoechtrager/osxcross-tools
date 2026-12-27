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


#include "harness/program.h"

#include <cstdlib>
#include <unistd.h>

#include "common/base/util/file.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace harness {

ut::RunResult runProgram(const std::vector<std::string> &args,
                         const std::string &dir,
                         const std::vector<std::string> &env,
                         const std::string &program) {
  std::vector<std::string> command(1, program.empty() ? programPath()
                                                      : program);
  command.insert(command.end(), args.begin(), args.end());

  // No program of the host is used for files that xc-project-build does not
  // compile.
  std::vector<std::string> environment = {
      "PATH=/usr/bin:/bin", "HOME=" + ut::tmpDir(), "USER=tester",
      "OSXCROSS_TOOLS_XC_PROJECT_BUILD_EXTERNAL_TOOLS=NO", "ACTOOL="};

  // The sanitizers of the test build report through the same variables.
  for (const char *name : {"ASAN_OPTIONS", "UBSAN_OPTIONS"}) {
    if (const char *value = getenv(name))
      environment.push_back(std::string(name) + "=" + value);
  }

  // An entry of env replaces the one of the same name.
  for (const std::string &entry : env) {
    const std::string name = entry.substr(0, entry.find('=') + 1);
    bool replaced = false;

    for (std::string &existing : environment) {
      if (existing.compare(0, name.size(), name) == 0) {
        existing = entry;
        replaced = true;
      }
    }

    if (!replaced)
      environment.push_back(entry);
  }

  return ut::runProcess(command, environment, std::string(),
                        dir.empty() ? ut::tmpDir() : dir,
                        6 * ut::DefaultTimeoutSeconds);
}

std::string programPath() {
  return ut::executableDir() + "/xc-project-build";
}

std::string linkPath() { return ut::executableDir() + "/xcodebuild"; }

std::string projectDir(const std::string &name) {
  if (name != "sync-folders" && name != "sync-types")
    return ut::sourceDir() + "/tests/projects/" + name;

  // Most files of these projects are written here, once for each test.
  const std::string dir = ut::tmpDir() + "/generated-" + name;

  if (access(dir.c_str(), F_OK)) {
    const ut::RunResult result = ut::runProcess(
        {"/usr/bin/env", "bash",
         ut::sourceDir() + "/tests/scripts/write-test-project.sh", name, dir},
        {"PATH=/usr/local/bin:/usr/bin:/bin"}, std::string(), std::string(),
        // The script starts some hundred processes, which takes a slow
        // system longer than the default.
        12 * ut::DefaultTimeoutSeconds);
    REQUIRE(result.exitCode == 0);
  }

  return dir;
}

std::string copyProject(const std::string &name) {
  const std::string copy = ut::tmpDir() + "/" + name;
  // cp would put a second copy into the first one.
  REQUIRE(util::removeTree(copy));
  const ut::RunResult result = ut::runProcess(
      {"/bin/cp", "-R", projectDir(name), copy}, {"PATH=/usr/bin:/bin"});
  REQUIRE(result.exitCode == 0);
  return copy;
}

} // namespace harness
