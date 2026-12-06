/***********************************************************************
 *  OSXCross xcodebuild                                                *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xcodebuild/COPYING.                     *
 ***********************************************************************/


#include "program/xcodebuild.h"

#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include <unistd.h>

#include "build/settings.h"
#include "program/list.h"
#include "program/options.h"
#include "program/selection.h"
#include "program/show-settings.h"
#include "project/container.h"
#include "util/file.h"

namespace program {
namespace {

void printError(const std::string &message) {
  std::cerr << "xcodebuild: error: " << message << std::endl;
}

std::string getCurrentDir() {
  std::vector<char> buffer(4096);

  while (!getcwd(buffer.data(), buffer.size())) {
    if (buffer.size() > (1u << 20))
      return ".";
    buffer.resize(buffer.size() * 2);
  }

  return buffer.data();
}

// The absolute path of the program, as Apple's xcodebuild shows its own.
std::string getProgramPath(const std::string &argv0) {
  if (argv0.find('/') != std::string::npos)
    return util::getRealPath(argv0);

  const char *path = getenv("PATH");
  const std::string list = path ? path : "";
  size_t start = 0;

  while (start <= list.size()) {
    size_t end = list.find(':', start);

    if (end == std::string::npos)
      end = list.size();

    const std::string dir = end > start ? list.substr(start, end - start)
                                        : ".";
    const std::string candidate = util::joinPath(dir, argv0);

    if (util::isExecutable(candidate) && util::isRegularFile(candidate))
      return util::getRealPath(candidate);

    start = end + 1;
  }

  return argv0;
}

// An argument as the invocation line shows it: in double quotes if it has
// spaces or quotes.
std::string quoteArgument(const std::string &arg) {
  if (!arg.empty() && arg.find_first_of(" \t\"'\\") == std::string::npos)
    return arg;

  std::string out = "\"";

  for (char c : arg) {
    if (c == '"' || c == '\\')
      out += '\\';
    out += c;
  }

  return out + "\"";
}

std::string formatInvocation(int argc, char **argv) {
  std::string out = "Command line invocation:\n    " +
                    quoteArgument(getProgramPath(argv[0]));

  for (int i = 1; i < argc; ++i)
    out += " " + quoteArgument(argv[i]);

  return out + "\n\n";
}

// The project or workspace of the options, or the one in the current
// directory, as an absolute path.
bool getContainerPath(const Options &options, std::string &path,
                      std::string &error) {
  const std::string &given =
      !options.project.empty() ? options.project : options.workspace;
  const std::string cwd = getCurrentDir();

  if (given.empty())
    return project::findContainer(cwd, path, error);

  path = given[0] == '/' ? given : util::joinPath(cwd, given);

  if (!util::isDirectory(path)) {
    error = "'" + given + "' does not exist.";
    return false;
  }

  return true;
}

int showBuildSettings(int argc, char **argv, const Options &options,
                      const Selection &selection) {
  // The tables are kept in a list, so that the blocks can point to them.
  std::vector<build::TargetSettings> results(selection.targets.size());
  std::vector<SettingsBlock> blocks;

  for (size_t i = 0; i < selection.targets.size(); ++i) {
    std::string error;

    if (!build::makeSettings(*selection.targets[i].project,
                             *selection.targets[i].target, selection.request,
                             results[i], error)) {
      printError(error);
      return FAILED;
    }

    SettingsBlock block;
    block.action = selection.request.action;
    block.target = selection.targets[i].target->name;
    block.table = &results[i].table;
    blocks.push_back(block);
  }

  if (options.json) {
    std::cout << formatBuildSettingsJSON(blocks);
    return SUCCEEDED;
  }

  std::cout << formatInvocation(argc, argv)
            << formatCommandLineSettings(selection.commandLineSettings)
            << formatBuildSettings(blocks);
  return SUCCEEDED;
}

} // unnamed namespace

int run(int argc, char **argv) {
  std::vector<std::string> args(argv + 1, argv + argc);
  Options options;
  std::string error;

  if (!parseOptions(args, options, error)) {
    printError(error);
    return USAGE_ERROR;
  }

  std::string path;

  if (!getContainerPath(options, path, error)) {
    printError(error);
    return NO_INPUT;
  }

  const char *user = getenv("USER");
  project::Container container;

  if (!project::openContainer(path, user ? user : "", container, error)) {
    printError(error);
    return FAILED;
  }

  if (options.list) {
    if (options.json) {
      std::cout << formatListJSON(container);
    } else {
      std::cout << formatInvocation(argc, argv) << formatList(container);
    }

    return SUCCEEDED;
  }

  Selection selection;

  if (!selectTargets(options, container, selection, error)) {
    printError(error);
    return FAILED;
  }

  if (options.showBuildSettings)
    return showBuildSettings(argc, argv, options, selection);

  printError("only -list and -showBuildSettings are implemented");
  return USAGE_ERROR;
}

} // namespace program
