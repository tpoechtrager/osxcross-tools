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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#include "common/base/util/build-info.h"

#include <cstring>

namespace util {

namespace {

const char *const CommitURL =
    "https://github.com/tpoechtrager/osxcross-tools/commit/";
const size_t ShortCommitLength = 8;

// Constant initialized, so that a registration in a static constructor of
// another file is not overwritten.
BuildInfo programInfo = {"", false, "unknown"};

} // unnamed namespace

std::string formatBuildInfo(const std::string &name, const BuildInfo &info) {
  const std::string commit = info.commit;
  std::string text = "OSXCross " + name + " ";

  if (commit.empty())
    text += "unknown commit";
  else
    text += getShortCommit(info);

  text += info.modified ? " (modified; built " : " (built ";
  text += std::string(info.date) + ")\n";

  if (!commit.empty())
    text += CommitURL + commit + "\n";

  return text;
}

std::string formatBuildInfo(const std::string &name) {
  return formatBuildInfo(name, programInfo);
}

std::string getShortCommit(const BuildInfo &info) {
  const std::string commit = info.commit;
  return commit.empty() ? "unknown" : commit.substr(0, ShortCommitLength);
}

std::string getShortCommit() { return getShortCommit(programInfo); }

BuildInfoRegistration::BuildInfoRegistration(const char *commit, bool modified,
                                             const char *date) {
  programInfo.commit = commit;
  programInfo.modified = modified;
  programInfo.date = date;
}

} // namespace util
