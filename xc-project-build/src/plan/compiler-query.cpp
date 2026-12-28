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

#include <algorithm>
#include <map>
#include <sstream>

#include "common/base/macho/file.h"
#include "common/base/macho/macho.h"
#include "common/base/platform/process.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"

namespace plan {
namespace {

struct Answer {
  std::string output; // standard output and standard error
  std::string error;  // set if the program cannot start
};

Answer ask(const LinkQuery &link,
                  const std::vector<std::string> &arguments) {
  static std::map<std::string, Answer> answers;
  std::vector<std::string> command = link.command;
  command.insert(command.end(), arguments.begin(), arguments.end());
  std::string key = link.dir + '\0';

  for (const std::string &item : link.environment)
    key += item + '\0';

  for (const std::string &item : command)
    key += item + '\0';

  const auto known = answers.find(key);

  if (known != answers.end())
    return known->second;

  Answer &answer = answers[key];
  platform::Process process;

  if (platform::startProcess(command, link.dir, link.environment, process,
                             answer.error)) {
    platform::waitForAny({&process});
    answer.output = process.output;
  }

  return answer;
}

// The first line of the output that is an absolute path and that accept takes;
// a warning can come before it.
std::string findPath(const std::string &output,
                     bool (*accept)(const std::string &path)) {
  std::istringstream lines(output);
  std::string line;

  while (std::getline(lines, line)) {
    line = util::trimSpace(line);

    if (!line.empty() && line[0] == '/' && accept(line))
      return line;
  }

  return std::string();
}

bool isAny(const std::string &) { return true; }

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

std::string findRuntimeLibrary(const LinkQuery &link, const std::string &name,
                               std::string &error) {
  // A compiler that does not find the file prints the name.
  const Answer file = ask(link, {"-print-file-name=" + name});
  error = file.error;
  std::string path = findPath(file.output, util::isRegularFile);

  if (path.empty() && error.empty()) {
    const Answer dir = ask(link, {"-print-resource-dir"});
    error = dir.error;
    const std::string resources = findPath(dir.output, isAny);

    if (!resources.empty())
      path = util::joinPath(resources, "lib/darwin/" + name);

    if (!util::isRegularFile(path))
      path.clear();
  }

  return path;
}

bool rejectsLinkerOption(const LinkQuery &link, const std::string &option,
                         std::string &error) {
  // The linker prints its version and then fails, as there is nothing to
  // link. Its complaint about the option is on standard error.
  const Answer answer =
      ask(link, {"-Wl," + option, "-Wl,-v", "-o", "/dev/null"});
  error = answer.error;
  return isRejected(answer.output, option);
}

bool rejectsObjectLinking(const LinkQuery &link, std::string &error) {
  const Answer answer =
      ask(link, {"-nostdlib", "-Wl,-r", "-Wl,-v", "-o", "/dev/null"});
  error = answer.error;
  return answer.output.find("`-r' is not yet implemented") !=
         std::string::npos;
}

bool hasArchitectures(const std::string &path,
                      const std::vector<std::string> &archs) {
  // Many targets have the same libraries.
  static std::map<std::string, macho::Container> containers;
  auto known = containers.find(path);

  if (known == containers.end()) {
    util::Bytes data;
    macho::Container container;
    std::string error;

    if (!util::readFile(path, data) || !macho::isMachO(data) ||
        !macho::parseContainer(data, container, error))
      container = macho::Container(); // none of the architectures

    known = containers.insert(std::make_pair(path, container)).first;
  }

  const std::vector<macho::Slice> &slices = known->second.slices;

  for (const std::string &arch : archs) {
    uint32_t type = 0;
    uint32_t subtype = 0;

    if (!macho::parseArchName(arch, type, subtype))
      return false;

    // Without the capability bits of the subtype.
    const auto matches = [type, subtype](const macho::Slice &slice) {
      return slice.cpuType == type &&
             (slice.cpuSubtype & 0xffffff) == (subtype & 0xffffff);
    };

    if (std::none_of(slices.begin(), slices.end(), matches))
      return false;
  }

  return !slices.empty();
}

} // namespace plan
