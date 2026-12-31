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


#include "package/manifest-sandbox.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>

#ifndef _WIN32
#include <pwd.h>
#include <unistd.h>
#endif

#include "common/base/platform/sandbox.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"

namespace package {

const char *const SandboxCondition = "XC_PROJECT_BUILD_SANDBOX";

namespace {

// The first argument of this program in the scripts:
//
//   -xc-compile-manifest <module cache> <swift> <arguments of swiftc>...
//   -xc-run-manifest <package or ""> <program> <path to read>... --
//       <arguments of the program>...
const char *const CompileCall = "-xc-compile-manifest";
const char *const RunCall = "-xc-run-manifest";

std::string quoteShell(const std::string &text) {
  std::string result = "'";

  for (char c : text) {
    if (c == '\'')
      result += "'\\''";
    else
      result += c;
  }

  return result + "'";
}

// A script that calls this program with the arguments and its own. The
// environment is cleaned here already, so that no process of the sandbox
// ever has it.
bool writeScript(const std::string &path,
                 const std::vector<std::string> &args) {
  std::string self;

  if (!util::readLink("/proc/self/exe", self))
    return false;

  std::string text =
      "#!/bin/sh\nexec /usr/bin/env -i \"HOME=$HOME\" "
      "${LD_LIBRARY_PATH+\"LD_LIBRARY_PATH=$LD_LIBRARY_PATH\"} " +
      quoteShell(self);

  for (const std::string &arg : args)
    text += " " + quoteShell(arg);

  text += " \"$@\"\n";
  return util::writeFile(path, util::Bytes(text.begin(), text.end())) &&
         util::setMode(path, 0755);
}

std::vector<std::string> getHomeDirectories() {
  std::vector<std::string> homes;
  const char *home = getenv("HOME");

  if (home && *home)
    homes.push_back(home);

#ifndef _WIN32
  const struct passwd *user = getpwuid(getuid());

  if (user && user->pw_dir && *user->pw_dir)
    homes.push_back(user->pw_dir);
#endif

  return homes;
}

// True if the home directory is dir or in it.
bool containsHome(const std::string &dir,
                  const std::vector<std::string> &homes) {
  const std::string real = util::getRealPath(dir);

  return std::any_of(homes.begin(), homes.end(),
                     [&real](const std::string &home) {
                       const std::string path = util::getRealPath(home) + "/";
                       return real == "/" ||
                              path.compare(0, real.size() + 1, real + "/") ==
                                  0;
                     });
}

platform::Sandbox makeSandbox() {
  platform::Sandbox sandbox;
  sandbox.hidden = getHomeDirectories();
  sandbox.environment = {"PATH=/usr/bin:/bin:/usr/sbin:/sbin", "HOME=/tmp",
                         "TMPDIR=/tmp", "LANG=C.UTF-8"};

  // The toolchain may need libraries that the system lacks. Links and ".." in
  // the paths may lead through directories that are not visible.
  const char *const value = getenv("LD_LIBRARY_PATH");
  const std::string list = std::string(value ? value : "") + ":";
  std::string libraries;

  for (size_t start = 0, end; (end = list.find(':', start)) != list.npos;
       start = end + 1) {
    const std::string dir = list.substr(start, end - start);

    if (dir.empty() || dir[0] != '/' || !util::isDirectory(dir) ||
        containsHome(dir, sandbox.hidden))
      continue;

    sandbox.readOnly.push_back(util::getRealPath(dir));
    libraries += (libraries.empty() ? "" : ":") + sandbox.readOnly.back();
  }

  if (!libraries.empty())
    sandbox.environment.push_back("LD_LIBRARY_PATH=" + libraries);

  return sandbox;
}

int runSandbox(const std::vector<std::string> &command,
               const platform::Sandbox &sandbox) {
  int exitCode = 0;
  std::string error;

  if (platform::runInSandbox(command, sandbox, exitCode, error))
    return exitCode;

  std::cerr << "error: cannot run Package.swift in a sandbox: " << error
            << std::endl;
  return 1;
}

int compile(const std::vector<std::string> &args) {
  const std::string &moduleCache = args[1];
  const std::string &swift = args[2];
  platform::Sandbox sandbox = makeSandbox();
  sandbox.writable.push_back(moduleCache);

  std::vector<std::string> command(1);
  std::string output;
  std::string manifest;
  std::vector<std::string> libraries;
  std::string toolchain =
      util::getDirName(util::getDirName(util::getRealPath(swift)));

  for (size_t i = 3; i < args.size(); ++i) {
    const std::string &arg = args[i];
    command.push_back(arg);

    if (arg.size() > 6 && arg.compare(arg.size() - 6, 6, ".swift") == 0)
      manifest = arg;

    if (i + 1 == args.size())
      break;

    if (arg == "-o") {
      output = args[++i];
      command.push_back(output);
    } else if (arg == "-vfsoverlay") {
      // With the manifest itself. SwiftPM makes a directory for the two.
      command.push_back(args[++i]);
      sandbox.readOnly.push_back(util::getDirName(args[i]));
    } else if (arg == "-L" || arg == "-I") {
      const std::string &dir = args[++i];
      command.push_back(dir);
      libraries.push_back(dir);

      // The swift of a version manager is not in the toolchain.
      const std::string end = "/lib/swift/pm/ManifestAPI";

      if (dir.size() > end.size() &&
          dir.compare(dir.size() - end.size(), end.size(), end) == 0 &&
          util::isExecutable(dir.substr(0, dir.size() - end.size()) +
                             "/bin/swiftc"))
        toolchain = dir.substr(0, dir.size() - end.size());
    }
  }

  if (output.empty() || manifest.empty()) {
    std::cerr << "error: unexpected call of the compiler for Package.swift"
              << std::endl;
    return 1;
  }

  // Without an overlay, the compiler reads the manifest itself.
  if (util::isRegularFile(manifest))
    sandbox.readOnly.push_back(manifest);

  libraries.push_back(toolchain);
  sandbox.readOnly.insert(sandbox.readOnly.end(), libraries.begin(),
                          libraries.end());
  sandbox.writable.push_back(util::getDirName(output));
  command[0] = toolchain + "/bin/swiftc";
  command.insert(command.end(), {"-module-cache-path", moduleCache,
                                 std::string("-D") + SandboxCondition});
  const int exitCode = runSandbox(command, sandbox);

  if (exitCode != 0)
    return exitCode;

  // While SwiftPM chooses versions, it reads manifests from the repositories.
  // They have the path /Package.swift then, and there is no directory.
  const std::string dir = util::getDirName(manifest);
  const bool havePackage = dir != "/" && util::isDirectory(dir);
  const std::string program = output + ".program";
  std::vector<std::string> run = {RunCall, havePackage ? dir : "", program};
  run.insert(run.end(), libraries.begin(), libraries.end());
  run.push_back("--");

  if (rename(output.c_str(), program.c_str()) != 0 ||
      !writeScript(output, run)) {
    std::cerr << "error: cannot write " << output << ": " << strerror(errno)
              << std::endl;
    return 1;
  }

  return 0;
}

int runManifest(const std::vector<std::string> &args) {
  platform::Sandbox sandbox = makeSandbox();
  size_t i = 3;

  for (; i < args.size() && args[i] != "--"; ++i)
    sandbox.readOnly.push_back(args[i]);

  std::vector<std::string> command = {args[2]};
  command.insert(command.end(), args.begin() + std::min(i + 1, args.size()),
                 args.end());
  sandbox.readOnly.push_back(args[2]);

  if (!args[1].empty()) {
    sandbox.readOnly.push_back(args[1]);
    sandbox.dir = util::getRealPath(args[1]);
  }

  // The file that SwiftPM opened for the result.
  for (size_t at = 1; at + 1 < command.size(); ++at) {
    if (command[at] == "-fileno")
      sandbox.descriptor = atoi(command[at + 1].c_str());
  }

  return runSandbox(command, sandbox);
}

} // unnamed namespace

bool prepareManifestSandbox(const std::string &dir, const std::string &swift,
                            std::string &script, std::string &error) {
  std::string reason;

  if (!platform::isSandboxAvailable(reason)) {
    error = "Package.swift is a program, and this system has no sandbox for "
            "it: " +
            reason +
            "\n  -IDEPackageSupportDisableManifestSandbox=YES runs it without "
            "one, so that it can read and write whatever you can.";
    return false;
  }

  const std::string moduleCache = dir + "/module-cache";
  script = dir + "/swiftc";

  if (!util::makeDirectories(moduleCache) ||
      !writeScript(script, {CompileCall, moduleCache, swift})) {
    error = "cannot write into " + dir + ": " + strerror(errno);
    return false;
  }

  return true;
}

bool isConfinedCall(const std::vector<std::string> &args) {
  return args.size() > 2 && (args[0] == CompileCall || args[0] == RunCall);
}

int runConfined(const std::vector<std::string> &args) {
  return args[0] == CompileCall ? compile(args) : runManifest(args);
}

} // namespace package
