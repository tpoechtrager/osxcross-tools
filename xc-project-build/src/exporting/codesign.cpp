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

#include "exporting/codesign.h"

#include "common/base/platform/process.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"

namespace exporting {

namespace {

// The value of a "Name=value" line of codesign -d, empty without one.
std::string getField(const std::string &output, const std::string &name) {
  const std::string key = "\n" + name + "=";
  const std::string text = "\n" + output;
  const size_t at = text.find(key);

  if (at == std::string::npos)
    return std::string();

  const size_t start = at + key.size();
  return text.substr(start, text.find('\n', start) - start);
}

std::string trim(const std::string &output) {
  return util::trimSpace(output);
}

} // unnamed namespace

bool runTool(const std::vector<std::string> &command, std::string &output) {
  platform::Process process;
  std::string error;

  if (!platform::startProcess(command, ".", std::vector<std::string>(),
                              process, error)) {
    output = error;
    return false;
  }

  platform::waitForAny(std::vector<platform::Process *>(1, &process));
  output = process.output;
  return process.exitCode == 0;
}

bool Codesign::read(const std::string &path, Signature &signature,
                    std::string &error) {
  signature = Signature();
  std::string output;

  if (!runTool({program, "-d", "-vvv", path}, output)) {
    if (output.find("is not signed at all") != std::string::npos)
      return true;

    error = path + ": unable to read the signature: " + trim(output);
    return false;
  }

  signature.isSigned = true;
  signature.identifier = getField(output, "Identifier");
  signature.team = getField(output, "TeamIdentifier");

  if (signature.team == "not set")
    signature.team.clear();

  // "CodeDirectory v=20500 size=.. flags=0x10000(runtime) ..."
  const size_t flags = output.find(" flags=");
  signature.hardenedRuntime =
      flags != std::string::npos &&
      output.substr(flags, output.find('\n', flags) - flags)
              .find("runtime") != std::string::npos;

  std::string xml;
  int exitCode = -1;

  if (!platform::captureOutput(
          {program, "-d", "--entitlements", "-", "--xml", path}, xml,
          exitCode) ||
      exitCode != 0) {
    error = path + ": unable to read the entitlements";
    return false;
  }

  if (!trim(xml).empty() &&
      (!plist::parse(xml, signature.entitlements) ||
       !signature.entitlements.isDict())) {
    error = path + ": the entitlements are not a property list";
    return false;
  }

  const std::string prefix = util::joinPath(work, "certificate");
  util::removeTree(prefix + "0");

  if (!runTool({program, "-d", "--extract-certificates=" + prefix, path},
               output)) {
    error = path + ": unable to read the certificates: " + trim(output);
    return false;
  }

  // An ad hoc signature has none.
  util::readFile(prefix + "0", signature.certificate);
  return true;
}

bool Codesign::verify(const std::string &path, bool deep, std::string &error) {
  std::vector<std::string> args = {"--verify", "--strict"};

  if (deep)
    args.push_back("--deep");

  args.push_back(path);
  return run(args, error);
}

bool Codesign::run(const std::vector<std::string> &args, std::string &error) {
  std::vector<std::string> command = {program};
  command.insert(command.end(), args.begin(), args.end());
  std::string output;

  if (runTool(command, output))
    return true;

  error = "codesign failed: " + trim(output);
  return false;
}

} // namespace exporting
