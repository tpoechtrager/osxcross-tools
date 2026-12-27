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


#include "plan/swift-compiler.h"

#include <map>

#include "common/base/json/json.h"
#include "common/base/platform/process.h"
#include "common/base/util/text.h"
#include "plan/program.h"

namespace plan {
namespace {

// The first line with text.
std::string getFirstLine(const std::string &text) {
  const std::string trimmed = util::trimSpace(text);
  return util::trimSpace(trimmed.substr(0, trimmed.find('\n')));
}

// The standard output of the command; false if it fails, and error then has
// the first line of what it wrote.
bool run(const std::vector<std::string> &command, std::string &output,
         std::string &error) {
  int exitCode = -1;

  if (platform::captureOutput(command, output, exitCode) && exitCode == 0)
    return true;

  // captureOutput() drops standard error, where the message is.
  std::vector<std::string> shell = {"/bin/sh", "-c", "exec \"$@\" 2>&1", "sh"};
  shell.insert(shell.end(), command.begin(), command.end());
  std::string message;

  if (platform::captureOutput(shell, message, exitCode))
    error = getFirstLine(message);

  if (error.empty())
    error = "cannot run " + command[0];

  return false;
}

// The command, and the arguments after it.
std::vector<std::string> add(std::vector<std::string> command,
                             const std::vector<std::string> &arguments) {
  command.insert(command.end(), arguments.begin(), arguments.end());
  return command;
}

void readTargetInfo(const std::string &output, SwiftCompiler &compiler) {
  json::Value root;
  const std::string invalid = "unexpected output of -print-target-info";

  if (!json::parse(output, root) ||
      !root["target"]["moduleTriple"].isString()) {
    compiler.error = invalid;
    return;
  }

  compiler.moduleTriple = root["target"]["moduleTriple"].string;
  const json::Value &paths = root["paths"]["runtimeLibraryPaths"];

  for (size_t i = 0; paths.isArray() && i < paths.size(); ++i)
    compiler.runtimeLibraryPaths.push_back(paths.values[i].string);

  const json::Value &resources = root["paths"]["runtimeResourcePath"];

  if (resources.isString())
    compiler.resourcePath = resources.string;
}

// What the compiler says about itself; asked once for each command.
struct Identity {
  std::string file;
  std::string version;
  std::string error;
};

const Identity &getIdentity(const Program &program, const std::string &sdk) {
  static std::map<std::vector<std::string>, Identity> identities;
  const auto known = identities.find(program.command);

  if (known != identities.end())
    return known->second;

  Identity &identity = identities[program.command];
  identity.file = program.file;

  if (!run(add(program.command, {"--version"}), identity.version,
           identity.error))
    return identity;

  std::string file, ignored;

  if (identity.file.empty() &&
      run({"xcrun", "--sdk", sdk, "-f", "swiftc"}, file, ignored))
    identity.file = util::trimSpace(file);

  return identity;
}

} // unnamed namespace

SwiftCompiler getSwiftCompiler(const settings::Table &archTable,
                                      const std::string &arch) {
  static std::map<std::vector<std::string>, SwiftCompiler> compilers;
  const std::string sdk = archTable.get("SDKROOT");
  const std::string suffix = archTable.get("LLVM_TARGET_TRIPLE_SUFFIX");
  const std::string triple =
      arch + "-apple-" + archTable.get("LLVM_TARGET_TRIPLE_OS_VERSION") +
      suffix;
  const std::string setting = archTable.get("SWIFT_EXEC");
  Program program;
  const bool found =
      findProgram(setting, archTable.get("SRCROOT"), "swiftc", program);

  // The SDK selects the platform of the swiftc that xcrun runs.
  if (program.command[0] == "xcrun")
    program.command.insert(program.command.begin() + 1, {"--sdk", sdk});

  // Two projects can have a compiler of their own at the same relative path.
  const std::vector<std::string> key =
      add({program.file, sdk, triple}, program.command);
  const auto known = compilers.find(key);

  if (known != compilers.end())
    return known->second;

  SwiftCompiler &compiler = compilers[key];
  compiler.moduleTriple = arch + "-apple-" +
                          archTable.get("SWIFT_PLATFORM_TARGET_PREFIX") +
                          suffix;
  compiler.command = program.command;

  if (!found) {
    compiler.error = "not a program that can run";
    return compiler;
  }

  // A relative path is relative to SRCROOT, where the steps run.
  if (program.command[0] != "xcrun" && !program.file.empty())
    program.command[0] = program.file;

  const Identity &identity = getIdentity(program, sdk);
  compiler.file = identity.file;
  compiler.version = identity.version;
  compiler.error = identity.error;
  std::string output;

  if (compiler.error.empty() &&
      run(add(program.command, {"-print-target-info", "-target", triple}),
          output, compiler.error))
    readTargetInfo(output, compiler);

  return compiler;
}

} // namespace plan
