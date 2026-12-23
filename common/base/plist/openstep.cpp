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

#include "common/base/plist/openstep.h"

#include <string>
#include <utility>

#include "common/base/util/text.h"

namespace plist {
namespace {

constexpr int MaxDepth = 64;

bool isUnquotedCharacter(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
         (c >= '0' && c <= '9') || c == '_' || c == '$' || c == '/' ||
         c == ':' || c == '.' || c == '-';
}

int hexDigit(char c) {
  if (c >= '0' && c <= '9')
    return c - '0';
  if (c >= 'a' && c <= 'f')
    return c - 'a' + 10;
  if (c >= 'A' && c <= 'F')
    return c - 'A' + 10;
  return -1;
}

// Recursive descent over text; pos is the next character to read.
struct Parser {
  explicit Parser(const std::string &input) : text(input), pos(0) {}

  const std::string &text;
  size_t pos;
  std::string error;

  bool atEnd() const { return pos >= text.size(); }
  char peek() const { return atEnd() ? '\0' : text[pos]; }

  // The line of pos, counted from 1.
  size_t line() const {
    size_t count = 1;

    for (size_t i = 0; i < pos && i < text.size(); ++i) {
      if (text[i] == '\n')
        ++count;
    }

    return count;
  }

  bool fail(const std::string &message) {
    if (error.empty())
      error = "line " + std::to_string(line()) + ": " + message;
    return false;
  }

  // Skips whitespace and comments; false for an unterminated /* comment.
  bool skipSpace() {
    while (!atEnd()) {
      const char c = text[pos];

      if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' ||
          c == '\v') {
        ++pos;
      } else if (c == '/' && pos + 1 < text.size() && text[pos + 1] == '/') {
        while (!atEnd() && text[pos] != '\n' && text[pos] != '\r')
          ++pos;
      } else if (c == '/' && pos + 1 < text.size() && text[pos + 1] == '*') {
        const size_t end = text.find("*/", pos + 2);

        if (end == std::string::npos)
          return fail("unterminated comment");

        pos = end + 2;
      } else {
        break;
      }
    }

    return true;
  }

  // Skips whitespace and the character c, if it comes next.
  bool consume(char c) {
    if (!skipSpace() || peek() != c)
      return false;

    ++pos;
    return true;
  }

  bool expect(char c) {
    if (consume(c))
      return true;

    if (atEnd())
      return fail(std::string("expected '") + c + "' before the end");

    return fail(std::string("expected '") + c + "'");
  }

  bool parseValue(Value &value, int depth) {
    if (!skipSpace())
      return false;

    if (atEnd())
      return fail("expected a value before the end");

    switch (text[pos]) {
    case '{':
      if (depth >= MaxDepth)
        return fail("values are nested too deeply");
      return parseDict(value, depth);
    case '(':
      if (depth >= MaxDepth)
        return fail("values are nested too deeply");
      return parseArray(value, depth);
    case '<':
      return parseData(value);
    case '"':
    case '\'':
      value.type = Value::STRING;
      return parseQuoted(value.string);
    default:
      value.type = Value::STRING;
      return parseUnquoted(value.string);
    }
  }

  bool parseDict(Value &value, int depth) {
    ++pos; // '{'
    return parseEntries(value, depth, /*braces=*/true);
  }

  // The entries of a dictionary, up to '}' or to the end of the text.
  bool parseEntries(Value &value, int depth, bool braces) {
    value.type = Value::DICT;

    for (;;) {
      if (braces ? consume('}') : skipSpace() && atEnd())
        return true;

      if (!error.empty())
        return false;

      std::string key;

      if (!skipSpace())
        return false;

      if (peek() == '"' || peek() == '\'') {
        if (!parseQuoted(key))
          return false;
      } else if (atEnd()) {
        return fail("expected '}' before the end");
      } else if (!parseUnquoted(key)) {
        return false;
      }

      if (consume(';')) {
        value.keys.push_back(key);
        value.values.push_back(makeString(key));
        continue;
      }

      if (!expect('='))
        return false;

      value.keys.push_back(std::move(key));
      value.values.push_back(Value());

      if (!parseValue(value.values.back(), depth + 1) || !expect(';'))
        return false;
    }
  }

  bool parseArray(Value &value, int depth) {
    value.type = Value::ARRAY;
    ++pos; // '('

    for (;;) {
      if (consume(')'))
        return true;

      if (!error.empty())
        return false;

      value.values.push_back(Value());

      if (!parseValue(value.values.back(), depth + 1))
        return false;

      if (consume(')'))
        return true;

      if (!expect(','))
        return false;
    }
  }

  // <0fbd 77>: pairs of hexadecimal digits, with whitespace between them.
  bool parseData(Value &value) {
    value.type = Value::DATA;
    ++pos; // '<'

    for (;;) {
      if (!skipSpace())
        return false;

      if (atEnd())
        return fail("unterminated data");

      if (text[pos] == '>') {
        ++pos;
        return true;
      }

      const int high = hexDigit(text[pos]);
      const int low = pos + 1 < text.size() ? hexDigit(text[pos + 1]) : -1;

      if (high < 0 || low < 0)
        return fail("invalid data");

      value.string += static_cast<char>(high << 4 | low);
      pos += 2;
    }
  }

  bool parseUnquoted(std::string &out) {
    const size_t start = pos;

    while (!atEnd() && isUnquotedCharacter(text[pos]))
      ++pos;

    if (pos == start)
      return fail(std::string("unexpected character '") + text[pos] + "'");

    out = text.substr(start, pos - start);
    return true;
  }

  // \U with up to four hexadecimal digits; pos is after the U.
  unsigned parseUnicodeEscape() {
    unsigned code = 0;

    for (int i = 0; i < 4 && !atEnd() && hexDigit(text[pos]) >= 0; ++i)
      code = code << 4 | static_cast<unsigned>(hexDigit(text[pos++]));

    return code;
  }

  bool parseEscape(std::string &out) {
    if (atEnd())
      return fail("unterminated string");

    const char c = text[pos++];

    switch (c) {
    case 'a': out += '\a'; return true;
    case 'b': out += '\b'; return true;
    case 'f': out += '\f'; return true;
    case 'n': out += '\n'; return true;
    case 'r': out += '\r'; return true;
    case 't': out += '\t'; return true;
    case 'v': out += '\v'; return true;
    case 'U': {
      unsigned code = parseUnicodeEscape();

      // A high surrogate followed by \U and a low surrogate is one
      // character; an unpaired surrogate cannot be written as UTF-8.
      if (code >= 0xD800 && code < 0xDC00 && pos + 1 < text.size() &&
          text[pos] == '\\' && text[pos + 1] == 'U') {
        const size_t saved = pos;
        pos += 2;
        const unsigned low = parseUnicodeEscape();

        if (low >= 0xDC00 && low < 0xE000)
          code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
        else
          pos = saved;
      }

      if (code >= 0xD800 && code < 0xE000)
        return fail("unpaired surrogate in a \\U escape");

      util::appendUTF8(out, code);
      return true;
    }
    default:
      break;
    }

    if (c >= '0' && c <= '7') {
      unsigned code = static_cast<unsigned>(c - '0');

      for (int i = 0; i < 2 && !atEnd() && text[pos] >= '0' &&
                      text[pos] <= '7'; ++i)
        code = code << 3 | static_cast<unsigned>(text[pos++] - '0');

      // Bytes from 0x80 on stand for characters of the NeXTSTEP encoding,
      // which Xcode never writes.
      if (code >= 0x80)
        return fail("octal escape above \\177");

      out += static_cast<char>(code);
      return true;
    }

    // \" \' \\ and a backslash before a line break stand for the character
    // itself, as does a backslash before any other character.
    out += c;
    return true;
  }

  bool parseQuoted(std::string &out) {
    const char quote = text[pos++];
    out.clear();

    for (;;) {
      if (atEnd())
        return fail("unterminated string");

      const char c = text[pos++];

      if (c == quote)
        return true;

      if (c == '\\') {
        if (!parseEscape(out))
          return false;
      } else {
        out += c;
      }
    }
  }
};

} // unnamed namespace

bool parseOpenStep(const std::string &text, Value &value, std::string &error) {
  Parser parser(text);
  value = Value();
  error.clear();

  if (parser.parseValue(value, 0) && parser.skipSpace() && parser.atEnd())
    return true;

  if (parser.error.empty())
    parser.fail("unexpected text after the value");

  error = parser.error;
  value = Value();
  return false;
}

bool parseStrings(const std::string &text, Value &value, std::string &error) {
  if (parseOpenStep(text, value, error))
    return true;

  Parser parser(text);
  error.clear();

  if (parser.parseEntries(value, 0, /*braces=*/false))
    return true;

  error = parser.error;
  value = Value();
  return false;
}

} // namespace plist
