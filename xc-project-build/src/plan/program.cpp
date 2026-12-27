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


#include "plan/program.h"

#include <algorithm>
#include <cstdlib>
#include <map>

#include "common/base/platform/process.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"

namespace plan {
namespace {

// The file that "xcrun -f name" finds; empty if it finds none.
std::string findByXcrun(const std::string &name) {
  static std::map<std::string, std::string> found;
  const auto known = found.find(name);

  if (known != found.end())
    return known->second;

  std::string output;
  int exitCode = -1;

  if (!platform::captureOutput({"xcrun", "-f", name}, output, exitCode) ||
      exitCode != 0)
    output.clear();

  return found[name] = util::trimSpace(output);
}

} // unnamed namespace

std::vector<std::string> getPathEntries() {
  const char *path = getenv("PATH");
  const std::string list = path ? path : "";
  std::vector<std::string> entries;

  for (size_t start = 0; start <= list.size();) {
    const size_t end = std::min(list.find(':', start), list.size());
    entries.push_back(list.substr(start, end - start));
    start = end + 1;
  }

  return entries;
}

std::string findInPath(
    const std::string &name,
    const std::function<bool(const std::string &dir, const std::string &file)>
        &accept) {
  for (const std::string &dir : getPathEntries()) {
    const std::string candidate =
        util::joinPath(dir.empty() ? "." : dir, name);

    if (util::isRegularFile(candidate) && util::isExecutable(candidate) &&
        (!accept || accept(dir, candidate)))
      return candidate;
  }

  return std::string();
}

bool findProgram(const std::string &value, const std::string &root,
                 const std::string &tool, Program &program) {
  program.command = {"xcrun", tool};
  program.file.clear();

  if (value.empty() || value == tool)
    return true;

  if (value.find('/') != std::string::npos) {
    const std::string file =
        value[0] == '/' ? value : util::joinPath(root, value);

    if (util::isRegularFile(file) && util::isExecutable(file)) {
      program.command = {value};
      program.file = file;
      return true;
    }
  } else {
    program.file = findByXcrun(value);

    if (!program.file.empty()) {
      program.command = {"xcrun", value};
      return true;
    }

    program.file = findInPath(value);

    if (!program.file.empty()) {
      program.command = {program.file};
      return true;
    }
  }

  program.file.clear();
  program.command = {value};
  return false;
}

} // namespace plan
