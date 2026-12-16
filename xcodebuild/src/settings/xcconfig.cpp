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


#include "settings/xcconfig.h"

#include <string>
#include <vector>

#include "common/util/file.h"

namespace settings {
namespace {

// Includes nested deeper than this are taken for a loop.
constexpr int MaxIncludeDepth = 32;

std::string trim(const std::string &text) {
  const size_t start = text.find_first_not_of(" \t");

  if (start == std::string::npos)
    return std::string();

  return text.substr(start, text.find_last_not_of(" \t") - start + 1);
}

bool parseText(const std::string &text, const std::string &path, int depth,
               XCConfig &config, std::string &error);

bool readFile(const std::string &path, int depth, XCConfig &config,
              std::string &error) {
  util::Bytes data;

  if (!util::readFile(path, data)) {
    error = "cannot read " + path;
    return false;
  }

  return parseText(util::toString(data), path, depth, config, error);
}

// #include "file" or #include? "file"; line is trimmed and starts with
// "#include".
bool parseInclude(const std::string &line, const std::string &origin,
                  const std::string &path, int depth, XCConfig &config,
                  std::string &error) {
  size_t pos = 8;
  const bool optional = pos < line.size() && line[pos] == '?';

  if (optional)
    ++pos;

  const std::string rest = trim(line.substr(pos));

  if (rest.size() < 2 || rest[0] != '"' || rest[rest.size() - 1] != '"') {
    error = origin + ": expected a quoted file name after #include";
    return false;
  }

  std::string file = rest.substr(1, rest.size() - 2);

  if (file.compare(0, 15, "<DEVELOPER_DIR>") == 0) {
    config.warnings.push_back(origin + ": skipped " + file +
                              " (no developer directory)");
    return true;
  }

  if (file.empty() || file[0] != '/')
    file = util::joinPath(util::getDirName(path), file);

  if (!util::isRegularFile(file)) {
    if (optional)
      return true;

    error = origin + ": cannot find the included file " + file;
    return false;
  }

  if (depth + 1 >= MaxIncludeDepth) {
    error = origin + ": includes are nested too deeply";
    return false;
  }

  return readFile(file, depth + 1, config, error);
}

bool parseText(const std::string &text, const std::string &path, int depth,
               XCConfig &config, std::string &error) {
  config.files.push_back(path);
  size_t lineNumber = 0;
  size_t start = 0;

  while (start < text.size()) {
    size_t end = text.find('\n', start);

    if (end == std::string::npos)
      end = text.size();

    std::string line = text.substr(start, end - start);
    start = end + 1;
    ++lineNumber;

    const std::string origin = path + ":" + std::to_string(lineNumber);
    const size_t comment = line.find("//");

    if (comment != std::string::npos)
      line.erase(comment);

    if (!line.empty() && line[line.size() - 1] == '\r')
      line.erase(line.size() - 1);

    line = trim(line);

    if (line.empty())
      continue;

    if (line.compare(0, 8, "#include") == 0) {
      if (!parseInclude(line, origin, path, depth, config, error))
        return false;
      continue;
    }

    // The '=' of the assignment is the first one after the brackets of the
    // conditions.
    size_t split = line.find_first_of("[=");

    while (split != std::string::npos && line[split] == '[') {
      const size_t close = line.find(']', split);

      split = close == std::string::npos
                  ? close
                  : line.find_first_not_of(" \t", close + 1);
    }

    if (split != std::string::npos && line[split] != '=')
      split = std::string::npos;

    Assignment assignment;

    if (split == std::string::npos ||
        !parseKey(line.substr(0, split), assignment)) {
      config.warnings.push_back(origin + ": ignored line '" + line + "'");
      config.invalidLines.push_back(line);
      continue;
    }

    assignment.value = trim(line.substr(split + 1));

    // A semicolon at the end, as in project.pbxproj, is not part of the
    // value.
    if (!assignment.value.empty() &&
        assignment.value[assignment.value.size() - 1] == ';')
      assignment.value = trim(
          assignment.value.substr(0, assignment.value.size() - 1));

    assignment.origin = origin;
    config.assignments.push_back(assignment);
  }

  return true;
}

} // unnamed namespace

bool readXCConfig(const std::string &path, XCConfig &config,
                  std::string &error) {
  config = XCConfig();
  config.path = path;
  return readFile(path, 0, config, error);
}

bool parseXCConfig(const std::string &text, const std::string &path,
                   XCConfig &config, std::string &error) {
  config = XCConfig();
  config.path = path;
  return parseText(text, path, 0, config, error);
}

} // namespace settings
