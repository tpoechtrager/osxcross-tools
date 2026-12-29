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

#include "command/parser.h"

#include "common/base/util/text.h"

namespace command {

namespace {

// Line breaks within a -c command are part of it.
bool isBlank(char c) { return c == ' ' || c == '\t'; }

void skipBlanks(const std::string &line, size_t &pos) {
  while (pos < line.size() && isBlank(line[pos]))
    ++pos;
}

// Reads up to the end of the line, or with 'word' to the first blank outside
// quotes. 'colons' gets the positions of the separating colons in 'out'.
bool read(const std::string &line, size_t &pos, bool word, std::string &out,
          std::vector<size_t> &colons) {
  // As in Apple's tool, each kind of quote counts on its own: '"q"' is q,
  // and "it's" has no end.
  bool single = false, twice = false;

  for (; pos < line.size(); ++pos) {
    char c = line[pos];

    if (c == '\\') {
      if (++pos == line.size())
        break;

      c = line[pos];
      out += c == 'n' ? '\n' : c == 't' ? '\t' : c;
    } else if (c == '\'') {
      single = !single;
    } else if (c == '"') {
      twice = !twice;
    } else if (!single && !twice && word && isBlank(c)) {
      break;
    } else {
      if (c == ':')
        colons.push_back(out.size());

      out += c;
    }
  }

  return !single && !twice;
}

} // unnamed namespace

Name findName(const std::string &line, size_t &pos) {
  static const struct {
    const char *text;
    Name name;
  } Names[] = {{"help", HELP},     {"?", HELP},        {"exit", EXIT},
               {"quit", EXIT},     {"save", SAVE},     {"revert", REVERT},
               {"clear", CLEAR},   {"print", PRINT},   {"ls", PRINT},
               {"set", SET},       {"add", ADD},       {"copy", COPY},
               {"cp", COPY},       {"delete", DELETE}, {"remove", DELETE},
               {"rm", DELETE},     {"merge", MERGE},   {"import", IMPORT}};

  for (const auto &entry : Names) {
    const std::string text = entry.text;

    if (util::asciiLower(line.substr(0, text.size())) == text) {
      pos = text.size();
      return entry.name;
    }
  }

  return UNKNOWN;
}

bool readWord(const std::string &line, size_t &pos, Word &word) {
  word = Word();
  skipBlanks(line, pos);

  if (pos >= line.size())
    return true;

  std::vector<size_t> colons;
  word.given = true;

  if (!read(line, pos, /*word=*/true, word.text, colons))
    return false;

  size_t start = 0;

  for (const size_t colon : colons) {
    word.parts.push_back(word.text.substr(start, colon - start));
    start = colon + 1;
  }

  word.parts.push_back(word.text.substr(start));
  word.trailing = !colons.empty() && colons.back() + 1 == word.text.size();
  return true;
}

bool readValue(const std::string &line, size_t &pos, std::string &value) {
  value.clear();
  skipBlanks(line, pos);
  std::vector<size_t> colons;
  return read(line, pos, /*word=*/false, value, colons);
}

} // namespace command
