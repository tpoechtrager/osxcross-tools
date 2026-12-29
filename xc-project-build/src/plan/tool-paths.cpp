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

#include "plan/tool-paths.h"

#include <cstring>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"

namespace plan {
namespace {

bool isShell(const std::string &shell) {
  const std::string name = util::getBaseName(shell);
  return name == "sh" || name == "bash" || name == "dash" || name == "ksh" ||
         name == "zsh";
}

// A character of a path that needs no quoting.
bool isPathCharacter(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
         (c >= '0' && c <= '9') || (c && strchr("_./-", c));
}

// Whether the quote at 'pos' opens a string, judged by the character before
// it. After another character, it may close one, as in "$X"/usr/bin/plutil.
// A quote that closes a string after a space, as in "$A "/usr/bin/plutil,
// cannot be told apart without a parser and counts as opening.
bool isOpeningQuote(const std::string &script, size_t pos) {
  return !pos ||
         std::string(" \t\r\n=(;&|<>").find(script[pos - 1]) !=
             std::string::npos;
}

// Whether the text at 'pos' is the whole path, not the end of one such as
// "$(xcode-select -p)/usr/bin/plutil" or "$X"/usr/bin/plutil, and not the
// start of a longer one.
bool isWholePath(const std::string &script, size_t pos, size_t size) {
  if (pos) {
    const char before = script[pos - 1];

    if (isPathCharacter(before) || before == '}' || before == ')')
      return false;

    if ((before == '"' || before == '\'') &&
        !isOpeningQuote(script, pos - 1))
      return false;
  }

  return pos + size >= script.size() || !isPathCharacter(script[pos + size]);
}

bool isUsable(const std::string &path) {
  for (char c : path) {
    if (!isPathCharacter(c))
      return false;
  }

  return true;
}

} // unnamed namespace

ToolPaths replaceToolPaths(const std::string &script, const std::string &shell,
                           const ScriptTools &tools) {
  ToolPaths result;
  result.script = script;

  if (!isShell(shell) || tools.directory.empty())
    return result;

  std::string replaced, refused;

  for (const ScriptTool &tool : tools.tools) {
    platform::FileInfo info;

    if (platform::getFileInfo(tool.fixedPath, /*followLinks=*/true, info))
      continue;

    const std::string link = util::joinPath(tools.directory, tool.name);
    const size_t size = tool.fixedPath.size();
    bool found = false;

    for (size_t pos = result.script.find(tool.fixedPath);
         pos != std::string::npos;
         pos = result.script.find(tool.fixedPath, pos + 1)) {
      if (!isWholePath(result.script, pos, size))
        continue;

      found = true;

      if (isUsable(link))
        result.script.replace(pos, size, link);
    }

    if (found) {
      std::string &list = isUsable(link) ? replaced : refused;
      list += (list.empty() ? "" : " and ") + tool.fixedPath;
    }
  }

  if (!refused.empty())
    result.note = "warning: " + refused + " not replaced in the script: a " +
                  "script cannot take the path " + tools.directory +
                  " without quotes";
  else if (!replaced.empty())
    result.note = "note: " + replaced + " replaced in the script by the " +
                  "tools in " + tools.directory;

  return result;
}

} // namespace plan
