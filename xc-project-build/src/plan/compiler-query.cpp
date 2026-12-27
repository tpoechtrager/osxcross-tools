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


#include "plan/compiler-query.h"

#include <map>
#include <sstream>

#include "common/base/platform/process.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"

namespace plan {
namespace {

// The standard output of the command with these arguments; empty if it
// fails.
std::string ask(std::vector<std::string> command, const std::string &argument) {
  command.push_back(argument);
  std::string output;
  int exitCode = -1;

  if (!platform::captureOutput(command, output, exitCode) || exitCode != 0)
    return std::string();

  return util::trimSpace(output);
}

std::string joinCommand(const std::vector<std::string> &command) {
  std::string joined;

  for (const std::string &argument : command)
    joined += argument + '\n';

  return joined;
}

// Whether a line of the output says that the option is not taken.
bool isRejected(const std::string &output, const std::string &option) {
  std::istringstream lines(output);
  std::string line;

  while (std::getline(lines, line)) {
    if (line.find(option) == std::string::npos)
      continue;

    for (const char *word : {"unknown", "unrecognized", "unsupported",
                             "ignoring", "not supported"}) {
      if (line.find(word) != std::string::npos)
        return true;
    }
  }

  return false;
}

} // unnamed namespace

std::string findRuntimeLibrary(const std::vector<std::string> &compiler,
                               const std::string &name) {
  static std::map<std::string, std::string> found;
  const std::string key = joinCommand(compiler) + name;
  const auto known = found.find(key);

  if (known != found.end())
    return known->second;

  // A compiler that does not find the file prints the name.
  std::string file = ask(compiler, "-print-file-name=" + name);

  if (file.empty() || file[0] != '/' || !util::isRegularFile(file)) {
    const std::string resources = ask(compiler, "-print-resource-dir");
    file = resources.empty()
               ? std::string()
               : util::joinPath(resources, "lib/darwin/" + name);

    if (!util::isRegularFile(file))
      file.clear();
  }

  return found[key] = file;
}

bool rejectsLinkerOption(const std::vector<std::string> &link,
                         const std::string &option) {
  static std::map<std::string, bool> rejected;
  const std::string key = joinCommand(link) + option;
  const auto known = rejected.find(key);

  if (known != rejected.end())
    return known->second;

  // The linker prints its version and then fails, as there is nothing to
  // link. Its complaint about the option is on standard error.
  std::vector<std::string> command = link;
  command.insert(command.end(),
                 {"-Wl," + option, "-Wl,-v", "-o", "/dev/null"});
  platform::Process process;
  std::string error;

  if (!platform::startProcess(command, "", {}, process, error))
    return rejected[key] = false;

  platform::waitForAny({&process});
  return rejected[key] = isRejected(process.output, option);
}

} // namespace plan
