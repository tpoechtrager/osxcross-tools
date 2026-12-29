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

#include "exec/script-tools.h"

#include <cstdlib>

#include "common/base/platform/platform.h"
#include "common/base/platform/process.h"
#include "common/base/util/file.h"
#include "common/base/util/format.h"
#include "common/base/util/output-file.h"
#include "common/base/util/text.h"
#include "common/crypto/md5.h"
#include "plan/program.h"

namespace exec {
namespace {

#ifdef __linux__
const bool NeedsSed = true;
const bool NeedsLn = true;
#elif defined(__OpenBSD__)
// sed takes the suffix of -i only attached to it; ln has -h.
const bool NeedsSed = true;
const bool NeedsLn = false;
#else
const bool NeedsSed = false;
const bool NeedsLn = false;
#endif

const char Marker[] = ".xc-project-build-tools";

// Both programs go through the arguments once, rotating them through "$@",
// which keeps empty arguments and those with spaces or newlines. Options end
// at the first operand, as with the programs of macOS. The names start with
// "xc_" so that they do not change variables of the environment.
const char ArgumentsStart[] = R"sh(#!/bin/sh
# Written by xc-project-build for the scripts of projects.
xc_state=
xc_count=$#
while [ "$xc_count" -gt 0 ]; do
  xc_arg=$1
  shift
  xc_count=$((xc_count - 1))
)sh";

// -i '' is in place without a backup: the empty argument goes. BSD sed also
// takes another next argument as the suffix, which is left alone, since GNU
// scripts write "sed -i -e ...".
const char SedArguments[] = R"sh(  if [ "$xc_state" = inplace ]; then
    xc_state=
    [ -n "$xc_arg" ] || continue
  fi
  case $xc_state in
  value) xc_state= ;;
  operands) ;;
  *)
    case $xc_arg in
    --) xc_state=operands ;;
    --expression | --file | --line-length) xc_state=value ;;
    --*) ;;
    -?*)
      xc_letters=${xc_arg#-}
      while [ -n "$xc_letters" ]; do
        xc_rest=${xc_letters#?}
        xc_letter=${xc_letters%"$xc_rest"}
        xc_letters=$xc_rest
        case $xc_letter in
        e | f | l)
          [ -n "$xc_letters" ] || xc_state=value
          break
          ;;
        i)
          [ -n "$xc_letters" ] || xc_state=inplace
          break
          ;;
        esac
      done
      ;;
    *) xc_state=operands ;;
    esac
    ;;
  esac
  set -- "$@" "$xc_arg"
done
)sh";

// -h does not follow a link to a directory, -n of GNU ln.
const char LnArguments[] = R"sh(  case $xc_state in
  value) xc_state= ;;
  operands) ;;
  *)
    case $xc_arg in
    --) xc_state=operands ;;
    --suffix | --target-directory) xc_state=value ;;
    --*) ;;
    -?*)
      xc_letters=${xc_arg#-}
      xc_arg=-
      while [ -n "$xc_letters" ]; do
        xc_rest=${xc_letters#?}
        xc_letter=${xc_letters%"$xc_rest"}
        xc_letters=$xc_rest
        case $xc_letter in
        h) xc_arg=${xc_arg}n ;;
        S | t)
          xc_arg=$xc_arg$xc_letter$xc_letters
          [ -n "$xc_letters" ] || xc_state=value
          break
          ;;
        *) xc_arg=$xc_arg$xc_letter ;;
        esac
      done
      ;;
    *) xc_state=operands ;;
    esac
    ;;
  esac
  set -- "$@" "$xc_arg"
done
)sh";

// Directories with the marker are skipped, so that no program starts another
// one of these, also if PATH has several of them. A program skips itself by
// the identity of the file, which also holds if the marker is gone.
const char RunNext[] = R"sh(xc_name=${0##*/}
IFS=:
set -f
for xc_dir in $PATH; do
  [ -n "$xc_dir" ] || xc_dir=.
  [ -e "$xc_dir/.xc-project-build-tools" ] && continue
  [ "$xc_dir/$xc_name" -ef "$0" ] && continue
  if [ -f "$xc_dir/$xc_name" ] && [ -x "$xc_dir/$xc_name" ]; then
    exec "$xc_dir/$xc_name" "$@"
  fi
done
echo "$xc_name: not found" >&2
exit 127
)sh";

std::string getSedProgram() {
  return std::string(ArgumentsStart) + SedArguments + RunNext;
}

std::string getLnProgram() {
  return std::string(ArgumentsStart) + LnArguments + RunNext;
}

// Replaces the file in one step, since other builds may run it.
// OutputFile writes a new file of a random name, so nothing that is already
// there is written to or removed, also not through a symbolic link.
bool writeProgram(const std::string &path, const std::string &text,
                  unsigned mode) {
  util::Bytes old;

  if (util::isExecutable(path) == ((mode & 0100) != 0) &&
      util::readRegularFile(path, old) && util::toString(old) == text)
    return true;

  util::OutputFile file;
  std::string error;

  return file.open(path, /*overwrite=*/true, {}, error) &&
         file.write(reinterpret_cast<const uint8_t *>(text.data()),
                    text.size()) &&
         util::setMode(file.getTemporaryPath(), mode) && file.commit(error);
}

// Whether "sed -i ''" needs the translation for the sed in PATH. A BSD sed,
// which some Linux systems have, takes the empty argument itself and would
// take the script as the suffix without it. GNU sed says "GNU sed" for
// --version, and so do those that take its options ("This is not GNU sed").
// The answer is kept for the PATH that it was asked with.
bool needsSed() {
#ifdef __linux__
  static std::string asked;
  static bool answer = false;
  std::string path;
  platform::getEnvironment("PATH", path);

  if (path.empty() || path != asked) {
    std::string output;
    int exitCode;
    asked = path;
    answer = platform::captureOutput({"sed", "--version"}, output, exitCode) &&
             output.find("GNU sed") != std::string::npos;
  }

  return answer;
#else
  return NeedsSed;
#endif
}

// The directory of a set of programs; empty if it cannot be named. Each set
// has its own, so that a host that shares the home directory with another one
// does not find a program in it that it does not need. The paths of the tools
// are part of the name, so a link in it never has to change.
std::string getToolsDirectory(bool sed, bool ln,
                              const std::vector<plan::ScriptTool> &tools) {
  std::string cache;

  if (!platform::getEnvironment("XDG_CACHE_HOME", cache) || cache.empty() ||
      cache[0] != '/') {
    std::string home;

    if (!platform::getEnvironment("HOME", home) || home.empty() ||
        home[0] != '/')
      return std::string();

    cache = util::joinPath(home, ".cache");
  }

  // PATH cannot name a directory with a colon.
  if (cache.find(':') != std::string::npos)
    return std::string();

  std::string name = sed && ln ? "sed-ln" : sed ? "sed" : ln ? "ln" : "";

  if (!tools.empty()) {
    std::string paths;

    for (const plan::ScriptTool &tool : tools)
      paths += tool.name + '\0' + tool.path + '\0';

    name += (name.empty() ? "tools-" : "-tools-") +
            util::toHex(util::toBytes(crypto::md5(paths)));
  }

  return util::joinPath(util::joinPath(cache, "xc-project-build/script-tools"),
                        name);
}

// The tool next to the program, or in PATH; empty if there is none.
std::string findTool(const std::string &name, const std::string &ownDir) {
  const std::string own = util::joinPath(ownDir, name);
  platform::FileInfo info;

  if (platform::getFileInfo(own, /*followLinks=*/true, info) &&
      info.type == platform::FILE_REGULAR && util::isExecutable(own))
    return own;

  return plan::findInPath(
      name, [](const std::string &dir, const std::string &) {
        platform::FileInfo marker;
        // Not the links of an outer build.
        return platform::isAbsolutePath(dir) &&
               !platform::getFileInfo(util::joinPath(dir, Marker),
                                      /*followLinks=*/true, marker);
      });
}

} // unnamed namespace

plan::ScriptTools findScriptTools(const std::string &programPath) {
  plan::ScriptTools result;
#ifdef __APPLE__
  static_cast<void>(programPath);
#else
  if (!platform::isAbsolutePath(programPath))
    return result;

  const char *const fixedPaths[] = {"/usr/bin/plutil",
                                    "/usr/libexec/PlistBuddy"};

  for (const char *fixedPath : fixedPaths) {
    plan::ScriptTool tool;
    tool.name = util::getBaseName(fixedPath);
    tool.fixedPath = fixedPath;
    tool.path = findTool(tool.name, util::getDirName(programPath));
    platform::FileInfo info;

    if (tool.path.empty() ||
        !platform::getFileInfo(tool.path, /*followLinks=*/true, info))
      continue;

    tool.identity = std::to_string(info.device) + ":" +
                    std::to_string(info.file) + ":" +
                    std::to_string(info.size) + ":" +
                    std::to_string(info.modificationTime);
    result.tools.push_back(tool);
  }

  if (!result.tools.empty())
    result.directory = getToolsDirectory(NeedsSed && needsSed(), NeedsLn,
                                         result.tools);
#endif
  return result;
}

bool writeScriptTools(const std::string &dir, bool sed, bool ln,
                      const std::vector<plan::ScriptTool> &tools) {
  if (!util::makeDirectories(dir) ||
      !writeProgram(util::joinPath(dir, Marker), "", 0644))
    return false;

  if (sed &&
      !writeProgram(util::joinPath(dir, "sed"), getSedProgram(), 0755))
    return false;

  if (ln && !writeProgram(util::joinPath(dir, "ln"), getLnProgram(), 0755))
    return false;

  for (const plan::ScriptTool &tool : tools) {
    const std::string link = util::joinPath(dir, tool.name);

    // Not util::makeSymlink(), which removes a link that steps that run at the
    // same time use.
    if (!platform::makeSymlink(tool.path, link) && !util::isSymlink(link))
      return false;
  }

  return true;
}

void addScriptTools(std::vector<std::string> &environment,
                    const plan::ScriptTools &tools) {
  const bool sed = NeedsSed && needsSed();

  if (!sed && !NeedsLn && tools.tools.empty())
    return;

  const std::string dir = getToolsDirectory(sed, NeedsLn, tools.tools);

  if (dir.empty() || !writeScriptTools(dir, sed, NeedsLn, tools.tools))
    return;

  for (std::string &entry : environment) {
    if (util::startsWith(entry, "PATH=")) {
      entry.insert(5, dir + ":");
      return;
    }
  }

  std::string path;

  if (!platform::getEnvironment("PATH", path) || path.empty())
    path = "/usr/bin:/bin";

  environment.push_back("PATH=" + dir + ":" + path);
}

std::string getScriptToolsSignature(const plan::ScriptTools &tools) {
  std::vector<std::string> environment;
  addScriptTools(environment, tools);

  if (environment.empty())
    return std::string();

  std::string signature = (NeedsSed && needsSed() ? getSedProgram() : "");

  if (NeedsLn)
    signature += getLnProgram();

  for (const plan::ScriptTool &tool : tools.tools)
    signature += tool.name + "=" + tool.path + " " + tool.identity + "\n";

  return signature;
}

} // namespace exec
