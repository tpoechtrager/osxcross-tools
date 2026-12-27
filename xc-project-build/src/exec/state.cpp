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


#include "exec/state.h"

#include <sstream>
#include <string>

#include <cerrno>
#include <cstdio>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"

namespace exec {

bool State::appendLines(const std::string &path, const std::string &lines) {
  changed = true;

  // The line before can be the incomplete one of an interrupted build.
  return (util::makeDirectories(util::getDirName(path)) &&
          platform::writeFile(path, util::toBytes("\n" + lines),
                              /*append=*/true)) ||
         platform::removeFile(path) || errno == ENOENT;
}

std::string State::getPath(const std::string &objRoot) {
  return util::joinPath(objRoot, "XCBuildData/osxcross-build-state.txt");
}

void State::load(const std::string &path) {
  records.clear();
  writers.clear();
  outputs.clear();
  changed = false;
  util::Bytes data;

  if (!util::readFile(path, data))
    return;

  std::istringstream lines(util::toString(data));
  std::string line;

  while (std::getline(lines, line)) {
    std::istringstream fields(line);
    std::string key;
    Record record;

    if (!(fields >> key >> record.signature >> record.inputs))
      continue;

    const std::string path =
        line.substr(key.size() + record.signature.size() + 2);

    if (key == "output" || key == "file")
      outputs[record.signature][path] = key == "file";
    else if (key == "writer")
      writers[path] = record.signature;
    else if (record.signature == "-")
      records.erase(key);
    else
      records[key] = record;
  }
}

bool State::save(const std::string &path) {
  if (!changed)
    return true;

  std::string text;

  for (const auto &entry : records)
    text += entry.first + " " + entry.second.signature + " " +
            entry.second.inputs + "\n";

  for (const auto &entry : writers)
    text += "writer " + entry.second + " " + entry.first + "\n";

  for (const auto &entry : outputs) {
    for (const auto &output : entry.second)
      text += std::string(output.second ? "file " : "output ") + entry.first +
              " " + output.first + "\n";
  }

  // A new file that replaces the old one, so that an interrupted build
  // does not leave half a file.
  const std::string temporary = path + ".new";

  if (!util::makeDirectories(util::getDirName(path)) ||
      !util::writeFile(temporary, util::toBytes(text)) ||
      rename(temporary.c_str(), path.c_str()))
    return false;

  changed = false;
  return true;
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
  changed = true;
}

void State::erase(const std::string &key) {
  if (records.erase(key))
    changed = true;
}

bool State::append(const std::string &path, const std::string &key) {
  Record record;

  if (!find(key, record))
    record.signature = record.inputs = "-";

  return appendLines(path, key + " " + record.signature + " " +
                               record.inputs + "\n");
}

std::string State::getWriter(const std::string &path) const {
  auto found = writers.find(path);
  return found == writers.end() ? std::string() : found->second;
}

bool State::setWriter(const std::string &path, const std::string &key,
                      const std::vector<std::string> &files) {
  std::string lines;

  for (const std::string &file : files) {
    // The file has one line for each path.
    if (file.find('\n') != std::string::npos || getWriter(file) == key)
      continue;

    writers[file] = key;
    lines += "writer " + key + " " + file + "\n";
  }

  return lines.empty() || appendLines(path, lines);
}

const Outputs &State::getOutputs(const std::string &place) {
  return outputs[place];
}

void State::setOutputs(const std::string &place, const Outputs &paths) {
  changed = true;
  outputs[place].clear();

  // The file has one line for each path.
  for (const auto &path : paths) {
    if (path.first.find('\n') == std::string::npos)
      outputs[place].insert(path);
  }
}

bool State::addOutputs(const std::string &path, const std::string &place,
                       const Outputs &files) {
  Outputs &known = outputs[place];
  std::string lines;

  for (const auto &file : files) {
    const auto found = known.find(file.first);

    // The file has one line for each path.
    if (file.first.find('\n') != std::string::npos ||
        (found != known.end() && found->second == file.second))
      continue;

    known[file.first] = file.second;
    lines += std::string(file.second ? "file " : "output ") + place + " " +
             file.first + "\n";
  }

  return lines.empty() || appendLines(path, lines);
}

bool State::isOutputOfOther(const std::string &path,
                            const std::string &place) const {
  for (const auto &entry : outputs) {
    if (entry.first != place && entry.second.count(path))
      return true;
  }

  return false;
}

} // namespace exec
