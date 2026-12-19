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

#include "common/tests/harness/fixtures.h"

#include <sstream>

#include "common/base/util/file.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace harness {

std::vector<uint8_t> loadFile(const std::string &path) {
  std::vector<uint8_t> data;

  if (!util::readFile(path, data))
    FAIL("cannot read " + path);

  return data;
}

std::vector<Case> loadCases(const std::string &directory) {
  const std::string dir = ut::dataDir() + "/" + directory;
  std::string manifest;

  if (!ut::readFile(dir + "/manifest.txt", manifest))
    FAIL("cannot read " + dir + "/manifest.txt");

  std::vector<Case> cases;
  std::istringstream lines(manifest);
  std::string line;

  while (std::getline(lines, line)) {
    size_t tab1 = line.find('\t');
    size_t tab2 = line.find('\t', tab1 + 1);

    if (tab1 == std::string::npos || tab2 == std::string::npos)
      continue;

    Case entry;
    entry.name = line.substr(0, tab1);
    entry.format = line.substr(tab1 + 1, tab2 - tab1 - 1);
    entry.ok = line.substr(tab2 + 1) == "ok";
    entry.input = loadFile(dir + "/" + entry.name + ".in");

    if (entry.ok)
      entry.expected = loadFile(dir + "/" + entry.name + ".out");

    cases.push_back(entry);
  }

  REQUIRE(!cases.empty());
  return cases;
}

} // namespace harness
