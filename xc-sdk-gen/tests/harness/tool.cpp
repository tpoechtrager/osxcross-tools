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

#include "harness/tool.h"

#include <algorithm>
#include <iostream>
#include <sstream>

#include "common/base/util/file.h"
#include "program/program.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace harness {

namespace {

Result runWith(const std::vector<std::string> &args, bool progressLine,
               bool ansi, const extract::SearchLocations *search) {
  Result result;
  std::ostringstream out;
  std::ostringstream err;
  std::streambuf *oldOut = std::cout.rdbuf(out.rdbuf());
  std::streambuf *oldErr = std::cerr.rdbuf(err.rdbuf());
  std::vector<std::string> all;
  all.push_back("--format");
  all.push_back("xz");
  all.insert(all.end(), args.begin(), args.end());
  result.status = program::run(all, progressLine, ansi, search);
  std::cout.rdbuf(oldOut);
  std::cerr.rdbuf(oldErr);
  result.out = out.str();
  result.err = err.str();
  return result;
}

} // unnamed namespace

Result runTool(const std::vector<std::string> &args, bool progressLine,
               bool ansi) {
  return runWith(args, progressLine, ansi, nullptr);
}

Result runToolSearching(const std::vector<std::string> &args,
                        const extract::SearchLocations &search) {
  return runWith(args, false, false, &search);
}

std::vector<std::string> filesIn(const std::string &dir) {
  std::vector<std::string> names;

  if (util::isDirectory(dir))
    REQUIRE(util::listDirectory(dir, names));

  std::sort(names.begin(), names.end());
  return names;
}

std::string freshDirectory(const std::string &name) {
  const std::string dir = ut::tmpDir() + "/" + name;
  ut::removeAll(dir);
  return dir;
}

} // namespace harness
