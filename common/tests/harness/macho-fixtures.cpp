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

#include "common/tests/harness/macho-fixtures.h"

#include <cstdlib>
#include <map>

#include "test-framework/files.h"
#include "test-framework/test.h"

namespace harness {

namespace {

typedef std::map<std::string, std::map<std::string, std::string>> Manifest;

const Manifest &readManifest(std::vector<std::string> *order = nullptr) {
  static std::vector<std::string> names;
  static const Manifest Entries = [] {
    Manifest entries;
    std::string text;
    REQUIRE(ut::readFile(dataPath("macho/manifest.txt"), text));

    for (const std::string &line : ut::splitLines(text)) {
      size_t pos = line.find(' ');
      const std::string name = line.substr(0, pos);
      names.push_back(name);

      while (pos != std::string::npos) {
        const size_t start = pos + 1;
        pos = line.find(' ', start);
        const std::string field = line.substr(start, pos - start);
        const size_t equals = field.find('=');

        if (equals != std::string::npos)
          entries[name][field.substr(0, equals)] = field.substr(equals + 1);
      }
    }

    return entries;
  }();

  if (order)
    *order = names;

  return Entries;
}

} // unnamed namespace

std::string dataPath(const std::string &name) {
  return ut::dataDir() + "/" + name;
}

util::Bytes readMachO(const std::string &name) {
  std::string content;

  if (!ut::readFile(dataPath("macho/" + name), content))
    FAIL("cannot read the fixture macho/" + name);

  return util::toBytes(content);
}

std::vector<std::string> signableMachOs() {
  std::vector<std::string> names, result;
  const Manifest &manifest = readManifest(&names);

  for (const std::string &name : names) {
    const auto entry = manifest.find(name);

    if (entry->second.count("fat") || name == "arm64-object" ||
        name == "arm64-noroom" || name == "ppc-noroom")
      continue;

    result.push_back(name);
  }

  return result;
}

std::string machoInfo(const std::string &name, const std::string &key) {
  const Manifest &manifest = readManifest();
  const auto entry = manifest.find(name);

  if (entry == manifest.end() || !entry->second.count(key))
    FAIL("the manifest has no " + key + " for macho/" + name);

  return entry->second.find(key)->second;
}

uint64_t machoNumber(const std::string &name, const std::string &key) {
  return strtoull(machoInfo(name, key).c_str(), nullptr, 10);
}

} // namespace harness
