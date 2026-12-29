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

#include "package/swiftpm.h"

#include <cstdlib>

#include "common/base/platform/process.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "package/manifest-sandbox.h"

namespace package {

bool SwiftPM::find(const std::string &swiftExec) {
  swift.clear();

  if (swiftExec.find('/') != std::string::npos) {
    const std::string beside =
        util::joinPath(util::getDirName(swiftExec), "swift");

    if (util::isExecutable(beside))
      swift = beside;
  }

  if (swift.empty()) {
    std::string output;
    int exitCode = 0;

    if (!platform::captureOutput({"xcrun", "-f", "swift"}, output, exitCode) ||
        exitCode != 0)
      return false;

    swift = output.substr(0, output.find('\n'));
  }

  if (!util::isExecutable(swift))
    return false;

  // The SDK of xcrun and of script phases is the one of the target;
  // manifests are compiled for the host. SwiftPM of macOS refuses an empty
  // SDKROOT, so the variable is removed.
  environment = {"SDKROOT", "GIT_TERMINAL_PROMPT=0"};

  // A toolchain of OSXCross may need libraries that the host lacks; xcrun
  // sets this for the tools that it runs, but it also sets SDKROOT.
  const std::string libs = util::joinPath(util::getDirName(swift),
                                          "../../../compat-libs");

  if (util::isDirectory(libs)) {
    const char *old = getenv("LD_LIBRARY_PATH");
    environment.push_back("LD_LIBRARY_PATH=" + libs +
                          (old && *old ? ":" + std::string(old) : ""));
  }

  return true;
}

bool SwiftPM::setSandbox(bool enabled, const std::string &dir,
                         std::string &error) {
#ifdef __APPLE__
  (void)dir;
  (void)error;

  if (!enabled)
    options.push_back("--disable-sandbox");

  return true;
#else
  if (!enabled)
    return true;

  std::string script;

  if (!prepareManifestSandbox(dir, swift, script, error))
    return false;

  environment.push_back("SWIFT_EXEC_MANIFEST=" + script);
  return true;
#endif
}

bool SwiftPM::run(const std::string &dir,
                  const std::vector<std::string> &args,
                  std::string &output) const {
  std::vector<std::string> command = {swift, "package"};
  command.insert(command.end(), options.begin(), options.end());
  command.insert(command.end(), args.begin(), args.end());
  platform::Process process;
  std::string error;

  if (!platform::startProcess(command, dir, environment, process, error)) {
    output = error;
    return false;
  }

  platform::waitForAny({&process});
  output = process.output;
  return process.exitCode == 0;
}

} // namespace package
