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
 *  exception for OpenSSL; see PlistBuddy/COPYING.                     *
 ***********************************************************************/

#ifndef OSXCROSS_PLISTBUDDY_COMMAND_PARSER_H
#define OSXCROSS_PLISTBUDDY_COMMAND_PARSER_H

// The words of a command line, with the quotes and backslashes of PlistBuddy.

#include <cstddef>
#include <string>
#include <vector>

namespace command {

enum Name {
  HELP,
  EXIT,
  SAVE,
  REVERT,
  CLEAR,
  PRINT,
  SET,
  ADD,
  COPY,
  DELETE,
  MERGE,
  IMPORT,
  UNKNOWN
};

// The command at the start of 'line', whose full name is enough: "Printx" is
// Print of "x". 'pos' is behind the name.
Name findName(const std::string &line, size_t &pos);

struct Word {
  Word() : given(false), trailing(false) {}

  bool given;       // there is a word, which may be empty: ""
  std::string text; // without quotes and backslashes
  // 'text' split at the colons without a backslash; quotes do not protect.
  std::vector<std::string> parts;
  bool trailing; // the last part is empty
};

// The next word; false for a quote without its end.
bool readWord(const std::string &line, size_t &pos, Word &word);

// The rest of the line as a value; false for a quote without its end.
bool readValue(const std::string &line, size_t &pos, std::string &value);

} // namespace command

#endif // OSXCROSS_PLISTBUDDY_COMMAND_PARSER_H
