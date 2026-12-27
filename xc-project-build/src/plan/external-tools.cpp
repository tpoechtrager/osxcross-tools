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


#include "plan/external-tools.h"

#include <cctype>

#include "common/base/platform/platform.h"
#include "common/base/platform/process.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "plan/paths.h"
#include "plan/program.h"

namespace plan {

const ExternalTool InterfaceBuilderTool = {"ibtool", "IBC_EXEC"};

const char *const ExternalToolsSetting =
    "OSXCROSS_TOOLS_XC_PROJECT_BUILD_EXTERNAL_TOOLS";

namespace {

// The origin of the settings that are given on the command line.
const char *const CommandLine = "on the command line";

enum Switch { SWITCH_UNSET, SWITCH_ON, SWITCH_OFF };

// A value of the switch for all tools. One that is neither on nor off turns
// the programs off.
Switch parseSwitch(const std::string &value, std::vector<std::string> &notes) {
  std::string lower = value;

  for (char &c : lower)
    c = static_cast<char>(tolower(static_cast<unsigned char>(c)));

  if (lower == "yes" || lower == "y" || lower == "true" || lower == "t")
    return SWITCH_ON;

  if (lower == "no" || lower == "n" || lower == "false" || lower == "f")
    return SWITCH_OFF;

  if (lower.find_first_not_of("0123456789") == std::string::npos)
    return lower.find_first_not_of('0') == std::string::npos ? SWITCH_OFF
                                                             : SWITCH_ON;

  notes.push_back(std::string("warning: ") + ExternalToolsSetting + " is '" +
                  value + "', neither YES nor NO; no external program is used");
  return SWITCH_OFF;
}

// The switch of the command line, else of the environment. A project can turn
// the programs off, but not on.
Switch getSwitch(const settings::Table &table,
                 std::vector<std::string> &notes) {
  const std::string value = table.get(ExternalToolsSetting);

  if (!value.empty()) {
    const Switch result = parseSwitch(value, notes);

    if (result == SWITCH_OFF ||
        table.getOrigin(ExternalToolsSetting) == CommandLine)
      return result;

    notes.push_back(std::string("note: ") + ExternalToolsSetting +
                    " of the project is not followed; set it on the command "
                    "line or in the environment");
  }

  std::string environment;

  if (platform::getEnvironment(ExternalToolsSetting, environment) &&
      !environment.empty())
    return parseSwitch(environment, notes);

  return SWITCH_UNSET;
}

bool canRun(const std::string &path) {
  return util::isRegularFile(path) && util::isExecutable(path);
}

// Why the program at an absolute path is not used; empty if it can be. Both
// the path and the file that it links to have to be outside of the
// directories of the project.
std::string getRejection(const std::string &path,
                         const std::vector<std::string> &forbidden) {
  const std::string absolute = platform::getAbsolutePath(path);
  const std::string real = util::getRealPath(path);

  for (const std::string &dir : forbidden) {
    if (isIn(absolute, dir) || isIn(real, util::getRealPath(dir)))
      return "it is in '" + dir + "', a directory of the project";
  }

  return std::string();
}

std::string getIdentity(const std::string &path) {
  const std::string real = util::getRealPath(path);
  platform::FileInfo info;

  if (!platform::getFileInfo(real, /*followLinks=*/true, info))
    return real;

  std::string developer;
  platform::getEnvironment("DEVELOPER_DIR", developer);
  return real + " " + std::to_string(info.size) + " " +
         std::to_string(info.modificationTime) + " " + developer;
}

// The first program of that name in PATH that can be used. Relative and
// empty entries are never searched.
std::string findInSafePath(const std::string &name,
                           const std::vector<std::string> &forbidden,
                           std::vector<std::string> &notes) {
  return findInPath(name, [&](const std::string &dir,
                              const std::string &candidate) {
    if (dir.empty() || !platform::isAbsolutePath(dir)) {
      notes.push_back("note: not using '" + candidate +
                      "' of the relative PATH entry '" + dir + "'");
      return false;
    }

    const std::string rejection = getRejection(candidate, forbidden);

    if (rejection.empty())
      return true;

    notes.push_back("note: not using '" + candidate + "', " + rejection);
    return false;
  });
}

} // unnamed namespace

ExternalTools::ExternalTools(bool enabled) : enabled(enabled) {}

bool ExternalTools::isFirstTime(const std::string &key) {
  return seen.insert(key).second;
}

std::vector<std::string>
ExternalTools::getForbidden(const settings::Table &table) const {
  std::vector<std::string> dirs;

  for (const char *setting :
       {"SRCROOT", "PROJECT_DIR", "WORKSPACE_DIR", "SYMROOT", "OBJROOT",
        "CONFIGURATION_BUILD_DIR", "BUILT_PRODUCTS_DIR", "DSTROOT"}) {
    std::string dir = table.get(setting);

    // WORKSPACE_DIR of a project without a workspace is the project itself.
    if (util::endsWith(dir, ".xcodeproj"))
      dir = util::getDirName(dir);

    // A DSTROOT of "/" would forbid every program.
    if (!dir.empty() && dir != "/" && platform::isAbsolutePath(dir))
      dirs.push_back(platform::getAbsolutePath(dir));
  }

  return dirs;
}

std::string
ExternalTools::getSearchPath(const std::vector<std::string> &forbidden) const {
  std::string path;

  for (const std::string &dir : getPathEntries()) {
    if (dir.empty() || !platform::isAbsolutePath(dir) ||
        !getRejection(dir, forbidden).empty())
      continue;

    path += (path.empty() ? "" : ":") + dir;
  }

  return path;
}

std::string
ExternalTools::findByXcrun(const std::string &name,
                           const settings::Table &table,
                           const std::vector<std::string> &forbidden,
                           std::vector<std::string> &notes) {
  const std::string xcrun = findInSafePath("xcrun", forbidden, notes);

  if (xcrun.empty())
    return std::string();

  const std::string sdk = table.get("SDKROOT");
  const std::string searchPath = getSearchPath(forbidden);
  const std::string key = xcrun + "\n" + sdk + "\n" + name + "\n" + searchPath;
  auto known = xcrunResults.find(key);

  if (known == xcrunResults.end()) {
    std::vector<std::string> args = {xcrun};

    if (!sdk.empty()) {
      args.push_back("--sdk");
      args.push_back(sdk);
    }

    args.push_back("-f");
    args.push_back(name);
    platform::Process process;
    std::string error;
    std::string result;

    if (platform::startProcess(args, "/", {"PATH=" + searchPath}, process,
                               error)) {
      platform::waitForAny({&process});

      // Messages can come before and after the path: the last line that is
      // the path of a program counts.
      std::string output = util::trimSpace(process.output);

      while (process.exitCode == 0 && result.empty() && !output.empty()) {
        const size_t newline = output.rfind('\n');
        const std::string line = util::trimSpace(
            newline == std::string::npos ? output : output.substr(newline + 1));

        if (platform::isAbsolutePath(line) && canRun(line))
          result = line;

        output.resize(newline == std::string::npos ? 0 : newline);
      }
    }

    known = xcrunResults.emplace(key, result).first;
  }

  const std::string &path = known->second;

  if (path.empty() || !canRun(path))
    return std::string();

  const std::string rejection = getRejection(path, forbidden);

  if (rejection.empty())
    return path;

  notes.push_back("note: not using '" + path + "' of xcrun, " + rejection);
  return std::string();
}

std::string ExternalTools::getSelectedDeveloperDir(
    const std::vector<std::string> &forbidden) {
  std::string value;

  if (developerDirKnown ||
      (platform::getEnvironment("DEVELOPER_DIR", value) && !value.empty()))
    return developerDir;

  developerDirKnown = true;
  std::vector<std::string> notes;
  const std::string program =
      findInSafePath("xcode-select", forbidden, notes);
  std::string output;
  int exitCode = -1;

  if (!program.empty() &&
      platform::captureOutput({program, "-p"}, output, exitCode) &&
      exitCode == 0)
    developerDir = " " + util::trimSpace(output);

  return developerDir;
}

ExternalProgram ExternalTools::find(const ExternalTool &tool,
                                    const settings::Table &table,
                                    std::vector<std::string> &notes) {
  ExternalProgram program;

  if (!enabled)
    return program;

  const Switch all = getSwitch(table, notes);
  const std::string value = table.get(tool.setting);

  // Alone, the path setting turns its program on only on the command line.
  if (all == SWITCH_OFF ||
      (all == SWITCH_UNSET &&
       (value.empty() || table.getOrigin(tool.setting) != CommandLine)))
    return program;

  const std::vector<std::string> forbidden = getForbidden(table);
  program.searchPath = getSearchPath(forbidden);
  std::string path;

  const auto invalid = [&](const std::string &reason) {
    program.status = ExternalProgram::INVALID;
    program.error =
        std::string(tool.setting) + " is '" + value + "', " + reason;
    return program;
  };

  if (value.find('/') != std::string::npos) {
    path = platform::getAbsolutePath(
        platform::isAbsolutePath(value)
            ? value
            : util::joinPath(table.get("SRCROOT"), value));

    if (!canRun(path))
      return invalid("which is not a program that can run");

    const std::string rejection = getRejection(path, forbidden);

    if (!rejection.empty())
      return invalid("which is not used: " + rejection);
  } else {
    const std::string name = value.empty() ? tool.name : value;
    path = findByXcrun(name, table, forbidden, notes);

    if (path.empty())
      path = findInSafePath(name, forbidden, notes);

    if (path.empty()) {
      if (!value.empty())
        return invalid("which is not a program that can run");

      program.status = ExternalProgram::NOT_FOUND;
      return program;
    }
  }

  program.status = ExternalProgram::FOUND;
  program.path = path;
  program.command = {path};
  program.identity = getIdentity(path) + getSelectedDeveloperDir(forbidden);
  return program;
}

ExternalProgram
ExternalTools::findAssetCompiler(const settings::Table &table,
                                 std::vector<std::string> &notes) {
  ExternalProgram program;

  if (!enabled)
    return program;

  std::string value;
  const bool given = platform::getEnvironment("ACTOOL", value);

  if (given && value.empty())
    return program;

  const std::vector<std::string> forbidden = getForbidden(table);
  std::string path;

  if (value.find('/') != std::string::npos) {
    path = platform::getAbsolutePath(value);
  } else {
    path = findInSafePath(given ? value : "actool", forbidden, notes);

    if (path.empty() && !given) {
      program.status = ExternalProgram::NOT_FOUND;
      return program;
    }
  }

  if (!canRun(path)) {
    program.status = ExternalProgram::INVALID;
    program.error = "ACTOOL is '" + value + "', which is not a program that "
                    "can run";
    return program;
  }

  auto own = ownPrograms.find(path);

  if (own == ownPrograms.end()) {
    std::string output;
    int exitCode = -1;
    const bool ran = platform::captureOutput(
        {path, "--version", "--output-format", "xml1"}, output, exitCode);
    own = ownPrograms
              .emplace(path, ran && exitCode == 0 &&
                                 output.find("<key>osxcross-version</key>") !=
                                     std::string::npos)
              .first;
  }

  program.status = ExternalProgram::FOUND;
  program.path = path;
  program.command = {path};
  program.identity = getIdentity(path) + getSelectedDeveloperDir(forbidden);
  program.searchPath = getSearchPath(forbidden);
  program.isOurs = own->second;
  return program;
}

std::string ExternalTools::findAvailable(const ExternalTool &tool,
                                         const settings::Table &table) {
  std::vector<std::string> notes;

  if (!enabled || getSwitch(table, notes) == SWITCH_OFF)
    return std::string();

  return findInSafePath(tool.name, getForbidden(table), notes);
}

} // namespace plan
