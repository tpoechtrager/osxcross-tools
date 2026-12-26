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



#include "program/compile-commands.h"

#include <map>
#include <string>
#include <vector>

#include "common/base/json/json.h"
#include "common/base/platform/process.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "exec/builtin.h"

namespace program {
namespace {

// The file of the tool that "xcrun name" runs; the name if xcrun finds none.
std::string findTool(const std::string &name) {
  std::string output;
  int exitCode = -1;

  if (!platform::captureOutput({"xcrun", "-f", name}, output, exitCode) ||
      exitCode != 0 || util::trimSpace(output).empty())
    return name;

  return util::trimSpace(output);
}

// The argument after 'option', or empty.
std::string getArgument(const std::vector<std::string> &command,
                        const std::string &option) {
  for (size_t i = 0; i + 1 < command.size(); ++i) {
    if (command[i] == option)
      return command[i + 1];
  }

  return std::string();
}

} // unnamed namespace

bool CompileCommands::add(const std::vector<exec::Target> &targets,
                          std::string &error) {
  std::map<std::string, std::string> tools;

  for (const exec::Target &target : targets) {
    for (const plan::Step &step : target.steps) {
      // A step without a command writes its content into its first output.
      if (step.command.empty()) {
        if (step.outputs.empty())
          continue;

        util::makeDirectories(util::getDirName(step.outputs[0]));

        if (!exec::runBuiltin(step, target.table, error))
          return false;

        continue;
      }

      if (step.kind != "CompileC")
        continue;

      // clangd takes the first word for the compiler, not "xcrun".
      std::vector<std::string> command = step.command;

      if (command.size() > 1 && command[0] == "xcrun") {
        std::string &tool = tools[command[1]];

        if (tool.empty())
          tool = findTool(command[1]);

        command.erase(command.begin());
        command[0] = tool;
      }

      plist::Value arguments = plist::makeArray();

      for (const std::string &argument : command)
        arguments.append(plist::makeString(argument));

      plist::Value entry = plist::makeDict();
      entry.set("arguments", arguments);
      entry.set("directory", plist::makeString(step.dir));
      entry.set("file", plist::makeString(getArgument(command, "-c")));
      entry.set("output", plist::makeString(getArgument(command, "-o")));
      entries.append(entry);
    }
  }

  return true;
}

bool CompileCommands::write(const std::string &path,
                            std::string &error) const {
  util::makeDirectories(util::getDirName(path));

  if (!util::writeFile(path, util::toBytes(json::write(entries)))) {
    error = "cannot write " + path;
    return false;
  }

  return true;
}

} // namespace program
