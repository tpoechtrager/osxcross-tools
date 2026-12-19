/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#include "extract/find-installed.h"

#include <algorithm>
#include <set>

#include "common/base/platform/platform.h"
#include "common/base/plist/plist.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "sdk/path.h"

namespace extract {

namespace {

const char *const ApplicationsDirectory = "/Applications";
const char *const SelectLink = "/var/db/xcode_select_link";
const char *const ToolsDirectory = "/Library/Developer/CommandLineTools";
// The package whose receipt has the version of the Command Line Tools.
const char *const ToolsReceipt =
    "/var/db/receipts/com.apple.pkg.CLTools_Executables.plist";

bool readPlist(const std::string &path, plist::Value &value) {
  std::vector<uint8_t> data;

  return util::readFile(path, data) &&
         plist::parse(std::string(data.begin(), data.end()), value);
}

std::string stringOf(const plist::Value &value) {
  return value.isString() ? value.string : std::string();
}

// The number at 'pos', up to the next '.'; 0 if there is something else.
// 'pos' is moved behind the '.'.
unsigned long versionPart(const std::string &version, size_t &pos) {
  unsigned long number = 0;
  bool digits = true;

  for (; pos < version.size() && version[pos] != '.'; pos++) {
    if (version[pos] < '0' || version[pos] > '9')
      digits = false;
    else
      number = number * 10 + static_cast<unsigned>(version[pos] - '0');
  }

  pos++;
  return digits ? number : 0;
}

// Compares two versions part by part as numbers ("16.10" is newer than
// "16.4"); a part that is not a number, or is missing, counts as 0.
int compareVersions(const std::string &a, const std::string &b) {
  size_t i = 0, j = 0;

  while (i < a.size() || j < b.size()) {
    const unsigned long x = versionPart(a, i);
    const unsigned long y = versionPart(b, j);

    if (x != y)
      return x > y ? 1 : -1;
  }

  return 0;
}

bool isBetaName(const std::string &name) {
  std::string lower = name;
  std::transform(lower.begin(), lower.end(), lower.begin(), [](char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
  });
  return lower.find("beta") != std::string::npos;
}

// Takes the root from the front of a path of the system.
std::string withoutRoot(const SearchLocations &locations,
                        const std::string &path) {
  return util::startsWith(path, locations.root)
             ? path.substr(locations.root.size())
             : path;
}

// An Xcode application directory with its Developer directory.
bool describeApplication(const SearchLocations &locations,
                         const std::string &application, Installation &out) {
  if (!util::isDirectory(application + "/Contents/Developer/Platforms"))
    return false;

  plist::Value version;
  out = Installation();
  out.path = application;
  out.display = withoutRoot(locations, application);
  out.name = util::getBaseName(application);
  out.beta = isBetaName(out.name);

  if (readPlist(application + "/Contents/version.plist", version))
    out.version = stringOf(version["CFBundleShortVersionString"]);

  return true;
}

bool describeTools(const SearchLocations &locations,
                   const std::string &directory, Installation &out) {
  if (!util::isDirectory(directory + "/SDKs"))
    return false;

  plist::Value receipt;
  out = Installation();
  out.tools = true;
  out.path = directory;
  out.display = withoutRoot(locations, directory);
  out.name = "Command Line Tools";

  if (readPlist(locations.root + ToolsReceipt, receipt))
    out.version = stringOf(receipt["PackageVersion"]);

  return true;
}

// The application that has a Contents/Developer directory, if 'directory' is
// that directory.
std::string applicationOf(const std::string &directory) {
  const std::string parent = util::getDirName(directory);

  if (util::getBaseName(directory) == "Developer" &&
      util::getBaseName(parent) == "Contents")
    return util::getDirName(parent);

  return std::string();
}

// A Developer directory (DEVELOPER_DIR, the link of xcode-select) or the
// directory of the Command Line Tools.
bool describeDirectory(const SearchLocations &locations,
                       const std::string &directory, Installation &out) {
  const std::string application = applicationOf(directory);

  if (!application.empty() && describeApplication(locations, application, out))
    return true;

  if (describeTools(locations, directory, out))
    return true;

  // A Developer directory that is not in an application.
  if (util::isDirectory(directory + "/Platforms")) {
    out = Installation();
    out.path = directory;
    out.display = withoutRoot(locations, directory);
    out.name = "Xcode";
    return true;
  }

  return false;
}

// The Xcode to take first: not a beta, then the newest, then by name.
bool takenBefore(const Installation &a, const Installation &b) {
  if (a.beta != b.beta)
    return !a.beta;

  const int order = compareVersions(a.version, b.version);
  return order != 0 ? order > 0 : a.name < b.name;
}

} // unnamed namespace

SearchLocations SearchLocations::system() {
  SearchLocations locations;
  locations.hasDeveloperDir =
      platform::getEnvironment("DEVELOPER_DIR", locations.developerDir) &&
      !locations.developerDir.empty();
  return locations;
}

bool findInstalled(const SearchLocations &locations, Found &found,
                   std::string &error) {
  found = Found();
  std::vector<Installation> all;
  std::set<std::string> seen;
  std::vector<std::string> names;

  // The Xcode applications, once for each directory that a link leads to.
  const std::string applications = locations.root + ApplicationsDirectory;

  if (util::listDirectory(applications, names)) {
    for (const std::string &name : names) {
      Installation installation;

      if (!sdk::isAppName(name) ||
          !describeApplication(locations, applications + "/" + name,
                               installation))
        continue;

      if (seen.insert(platform::getRealPath(installation.path)).second)
        all.push_back(installation);
    }
  }

  std::sort(all.begin(), all.end(), takenBefore);
  Installation tools;
  const bool haveTools =
      describeTools(locations, locations.root + ToolsDirectory, tools);
  Installation chosen;
  bool have = false;

  if (locations.hasDeveloperDir) {
    if (!describeDirectory(locations, locations.developerDir, chosen)) {
      error = "DEVELOPER_DIR=" + locations.developerDir +
              " is not an Xcode (Contents/Developer) or Command Line Tools "
              "directory";
      return false;
    }

    found.reason = "DEVELOPER_DIR";
    have = true;
  }

  std::string target;

  if (!have &&
      platform::readLink(locations.root + SelectLink, target) &&
      describeDirectory(locations, locations.root + target, chosen) &&
      !chosen.tools) {
    found.reason = "xcode-select";
    have = true;
  }

  if (!have && !all.empty()) {
    chosen = all[0];
    found.reason = chosen.beta ? "no Xcode without beta in its name"
                               : "the newest Xcode in /Applications";
    have = true;
  }

  if (!have && haveTools) {
    chosen = tools;
    found.reason = "no Xcode is installed";
    have = true;
  }

  if (!have) {
    error = std::string("no Xcode in ") + ApplicationsDirectory +
            " and no Command Line Tools in " + ToolsDirectory +
            "; give an .xip, .aea, .dmg or the directory of an installation";
    return false;
  }

  found.chosen = chosen;
  const std::string chosenReal = platform::getRealPath(chosen.path);
  const std::string chosenApplication =
      platform::getRealPath(applicationOf(chosen.path));

  for (const Installation &installation : all) {
    const std::string real = platform::getRealPath(installation.path);

    if (real != chosenReal && real != chosenApplication)
      found.others.push_back(installation);
  }

  if (haveTools && platform::getRealPath(tools.path) != chosenReal)
    found.others.push_back(tools);

  return true;
}

void reportFound(const Found &found, Reporter &report) {
  const Installation &chosen = found.chosen;
  report.line(NORMAL, "Using " + chosen.display + " (" +
                          (chosen.tools ? chosen.name
                                        : "Xcode" +
                                              (chosen.version.empty()
                                                   ? std::string()
                                                   : " " + chosen.version)) +
                          ", " + found.reason + ")");

  if (found.others.empty())
    return;

  std::string list;

  for (const Installation &other : found.others) {
    list += (list.empty() ? "" : ", ") + other.display +
            (other.version.empty() ? "" : " (" + other.version + ")");
  }

  report.line(NORMAL, "Also installed: " + list +
                          "; pass its path to use another one");
}

} // namespace extract
