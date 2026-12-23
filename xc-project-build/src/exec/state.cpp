/***********************************************************************
 *  OSXCross xcodebuild                                                *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xcodebuild/COPYING.                     *
 ***********************************************************************/


#include "exec/state.h"

#include <sstream>
#include <string>

#include <cstdio>

#include "common/base/util/file.h"

namespace exec {

std::string State::getPath(const std::string &objRoot) {
  return util::joinPath(objRoot, "XCBuildData/osxcross-build-state.txt");
}

void State::load(const std::string &path) {
  records.clear();
  util::Bytes data;

  if (!util::readFile(path, data))
    return;

  std::istringstream lines(util::toString(data));
  std::string line;

  while (std::getline(lines, line)) {
    std::istringstream fields(line);
    std::string key;
    Record record;

    if (fields >> key >> record.signature >> record.inputs)
      records[key] = record;
  }
}

bool State::save(const std::string &path) const {
  std::string text;

  for (const auto &entry : records)
    text += entry.first + " " + entry.second.signature + " " +
            entry.second.inputs + "\n";

  // A new file that replaces the old one, so that an interrupted build
  // does not leave half a file.
  const std::string temporary = path + ".new";
  return util::makeDirectories(util::getDirName(path)) &&
         util::writeFile(temporary, util::toBytes(text)) &&
         !rename(temporary.c_str(), path.c_str());
}

bool State::find(const std::string &key, Record &record) const {
  auto found = records.find(key);

  if (found == records.end())
    return false;

  record = found->second;
  return true;
}

void State::set(const std::string &key, const Record &record) {
  records[key] = record;
}

void State::erase(const std::string &key) { records.erase(key); }

} // namespace exec
