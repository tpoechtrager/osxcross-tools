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

#include <algorithm>
#include <string>
#include <vector>

#include "common/base/util/file.h"
#include "common/base/util/text.h"

namespace settings {
namespace {

// Includes nested deeper than this are taken for a loop.
constexpr size_t MaxIncludeDepth = 32;

struct Reader {
  Reader(const std::string &projectDir, XCConfig &config)
      : projectDir(projectDir), config(config) {}

  std::string projectDir;
  // The files that are being read, each included by the one before it.
  std::vector<std::string> open;
  XCConfig &config;
};

bool parseText(const std::string &text, const std::string &path,
               Reader &reader, std::string &error);

bool readFile(const std::string &path, Reader &reader, std::string &error) {
  util::Bytes data;

  if (!util::readFile(path, data)) {
    error = "cannot read " + path;
    return false;
  }

  return parseText(util::toString(data), path, reader, error);
}

// The path of an included file or an empty string. Xcode looks next to the
// including file, then next to the files that include that one, then in the
// directory of the project.
std::string findInclude(const std::string &file, const Reader &reader) {
  if (!file.empty() && file[0] == '/')
    return util::isRegularFile(file) ? file : std::string();

  for (size_t i = reader.open.size(); i-- > 0;) {
    const std::string path =
        util::joinPath(util::getDirName(reader.open[i]), file);

    if (util::isRegularFile(path))
      return path;
  }

  const std::string path = util::joinPath(reader.projectDir, file);
  return !reader.projectDir.empty() && util::isRegularFile(path)
             ? path
             : std::string();
}

// #include "file" or #include? "file"; directive is trimmed and starts with
// "include".
bool parseInclude(const std::string &directive, const std::string &origin,
                  Reader &reader, std::string &error) {
  size_t pos = 7;
  const bool optional = pos < directive.size() && directive[pos] == '?';

  if (optional)
    ++pos;

  const std::string rest = util::trimBlanks(directive.substr(pos));

  // Xcode needs a blank before the name.
  if (directive.find_first_of(" \t") != pos || rest.size() < 2 ||
      rest[0] != '"' || rest[rest.size() - 1] != '"') {
    error = origin + ": expected a quoted file name after #include";
    return false;
  }

  std::string file = rest.substr(1, rest.size() - 2);

  if (file.compare(0, 15, "<DEVELOPER_DIR>") == 0) {
    reader.config.warnings.push_back(origin + ": skipped " + file +
                                     " (no developer directory)");
    return true;
  }

  if (util::getBaseName(file).find('.') == std::string::npos &&
      findInclude(file, reader).empty())
    file += ".xcconfig";

  const std::string path = findInclude(file, reader);

  if (path.empty()) {
    if (optional)
      return true;

    error = origin + ": cannot find the included file " + file;
    return false;
  }

  if (std::find(reader.open.begin(), reader.open.end(), path) !=
      reader.open.end()) {
    reader.config.warnings.push_back(origin + ": skipped the include of " +
                                     file + ", which includes this file");
    return true;
  }

  // The names of the files of a loop can differ, for example "a/../a/x".
  if (reader.open.size() >= MaxIncludeDepth) {
    error = origin + ": includes are nested too deeply";
    return false;
  }

  return readFile(path, reader, error);
}

// The start of the first line end at or after pos: LF, CR or U+2028.
size_t findLineEnd(const std::string &text, size_t pos, size_t &length) {
  const size_t end = text.find_first_of("\n\r", pos);
  const size_t separator = text.find("\xe2\x80\xa8", pos);
  length = separator < end ? 3 : 1;
  return std::min(std::min(end, separator), text.size());
}

// The next line without its comment and the blanks around it.
std::string readLine(const std::string &text, size_t &pos,
                     size_t &lineNumber) {
  size_t length = 0;
  const size_t end = findLineEnd(text, pos, length);
  std::string line = text.substr(pos, end - pos);
  pos = end + length;

  if (length == 1 && text.compare(end, 2, "\r\n") == 0)
    ++pos;

  ++lineNumber;
  const size_t comment = line.find("//");

  if (comment != std::string::npos)
    line.erase(comment);

  return util::trimBlanks(line);
}

// Reads the lines of a value that starts in 'line'. A backslash at the end of
// a line continues the value, with one space between the parts. A semicolon
// at the end of the last line, as in project.pbxproj, is not part of it.
std::string readValue(std::string line, const std::string &text, size_t &pos,
                      size_t &lineNumber) {
  std::string value;

  for (;;) {
    line = util::trimBlanks(line);
    const std::string space = value.empty() || line.empty() ? "" : " ";
    const char last = line.empty() ? 0 : line[line.size() - 1];

    if (last == '\\' || last == ';')
      line = util::trimBlanks(line.substr(0, line.size() - 1));

    if (!line.empty() || last == ';')
      value += space + line;

    if (last != '\\' || pos >= text.size())
      return value;

    line = readLine(text, pos, lineNumber);
  }
}

bool parseText(const std::string &text, const std::string &path,
               Reader &reader, std::string &error) {
  XCConfig &config = reader.config;
  config.files.push_back(path);
  reader.open.push_back(path);
  size_t lineNumber = 0;
  size_t pos = 0;

  while (pos < text.size()) {
    const std::string line = readLine(text, pos, lineNumber);
    const std::string origin = path + ":" + std::to_string(lineNumber);

    if (line.empty())
      continue;

    if (line[0] == '#') {
      const std::string directive = util::trimBlanks(line.substr(1));

      if (directive.compare(0, 7, "include") == 0) {
        if (!parseInclude(directive, origin, reader, error))
          return false;
        continue;
      }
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
        !parseKey(line.substr(0, split), /*xcconfig=*/true, assignment)) {
      config.warnings.push_back(origin + ": ignored line '" + line + "'");
      config.invalidLines.push_back(line);
      continue;
    }

    assignment.value =
        readValue(line.substr(split + 1), text, pos, lineNumber);
    assignment.origin = origin;
    config.assignments.push_back(assignment);
  }

  reader.open.pop_back();
  return true;
}

} // unnamed namespace

bool readXCConfig(const std::string &path, const std::string &projectDir,
                  XCConfig &config, std::string &error) {
  config = XCConfig();
  config.path = path;
  Reader reader(projectDir, config);
  return readFile(path, reader, error);
}

bool parseXCConfig(const std::string &text, const std::string &path,
                   XCConfig &config, std::string &error) {
  config = XCConfig();
  config.path = path;
  Reader reader(std::string(), config);
  return parseText(text, path, reader, error);
}

} // namespace settings
