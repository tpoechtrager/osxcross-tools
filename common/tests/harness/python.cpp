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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#include "common/tests/harness/python.h"

#include <cstdlib>

#include "test-framework/files.h"
#include "test-framework/test.h"

namespace harness {

std::string requirePython() {
  static const std::string Path = [] {
    std::vector<std::string> dirs;
    const char *path = getenv("PATH");
    const std::string list = path ? path : "";

    for (size_t start = 0; start <= list.size();) {
      size_t end = list.find(':', start);

      if (end == std::string::npos)
        end = list.size();

      if (end > start)
        dirs.push_back(list.substr(start, end - start));

      start = end + 1;
    }

    dirs.push_back("/usr/bin");
    dirs.push_back("/usr/local/bin");

    for (const std::string &dir : dirs) {
      if (ut::pathExists(dir + "/python3"))
        return dir + "/python3";
    }

    return std::string();
  }();

  if (Path.empty())
    SKIP("python3 is not installed");

  return Path;
}

ut::RunResult runPython(const std::string &script,
                        const std::vector<std::string> &args) {
  std::vector<std::string> command = {requirePython(), "-I", "-c", script};
  command.insert(command.end(), args.begin(), args.end());

  const ut::RunResult result =
      ut::runProcess(command, {"PATH=/usr/bin:/bin", "HOME=" + ut::tmpDir()},
                     std::string(), ut::tmpDir(),
                     6 * ut::DefaultTimeoutSeconds);

  if (result.exitCode != 0)
    FAIL("python3 failed:\n" + result.err);

  return result;
}

} // namespace harness
