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

#include "common/base/json/json.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "common/base/util/text.h"

namespace json {
namespace {

constexpr int MaxDepth = 64;

const Value NoValue;

// Recursive descent over text; pos is the next character to read.
struct Parser {
  Parser(const std::string &input, size_t maxValues)
      : text(input), pos(0), valuesLeft(maxValues) {}

  const std::string &text;
  size_t pos;
  size_t valuesLeft;
  ParseError failure = PARSE_INVALID;

  bool atEnd() const { return pos >= text.size(); }
  char peek() const { return atEnd() ? '\0' : text[pos]; }

  void skipSpace() {
    while (!atEnd() && (text[pos] == ' ' || text[pos] == '\t' ||
                        text[pos] == '\n' || text[pos] == '\r'))
      ++pos;
  }

  // Skip whitespace and the character c, if it comes next.
  bool consume(char c) {
    skipSpace();

    if (atEnd() || text[pos] != c)
      return false;

    ++pos;
    return true;
  }

  bool parseValue(Value &value, int depth) {
    skipSpace();

    if (atEnd())
      return false;

    if (!valuesLeft) {
      failure = PARSE_TOO_MANY_VALUES;
      return false;
    }

    --valuesLeft;

    if ((text[pos] == '{' || text[pos] == '[') && depth >= MaxDepth) {
      failure = PARSE_TOO_DEEP;
      return false;
    }

    // depth: the number of objects and arrays this value is nested in.
    switch (text[pos]) {
    case '{':
      return parseObject(value, depth);
    case '[':
      return parseArray(value, depth);
    case '"':
      value.type = Value::STRING;
      return parseString(value.string);
    case 't':
      value.boolean = true;
      return parseLiteral("true", value, Value::BOOLEAN);
    case 'f':
      return parseLiteral("false", value, Value::BOOLEAN);
    case 'n':
      return parseLiteral("null", value, Value::NONE);
    default:
      return parseNumber(value);
    }
  }

  bool parseObject(Value &value, int depth) {
    value.type = Value::OBJECT;
    ++pos; // '{'

    if (consume('}'))
      return true;

    do {
      std::string key;

      skipSpace();

      if (peek() != '"' || !parseString(key) || !consume(':'))
        return false;

      value.keys.push_back(std::move(key));
      value.values.push_back(Value());

      if (!parseValue(value.values.back(), depth + 1))
        return false;
    } while (consume(','));

    return consume('}');
  }

  bool parseArray(Value &value, int depth) {
    value.type = Value::ARRAY;
    ++pos; // '['

    if (consume(']'))
      return true;

    do {
      value.values.push_back(Value());

      if (!parseValue(value.values.back(), depth + 1))
        return false;
    } while (consume(','));

    return consume(']');
  }

  bool parseLiteral(const char *word, Value &value, Value::Type type) {
    const size_t len = strlen(word);

    if (text.compare(pos, len, word))
      return false;

    value.type = type;
    pos += len;
    return true;
  }

  // -?(0|[1-9][0-9]*)(\.[0-9]+)?([eE][+-]?[0-9]+)?, kept as written.
  bool parseNumber(Value &value) {
    const size_t start = pos;

    auto digits = [&]() {
      const size_t first = pos;
      while (peek() >= '0' && peek() <= '9')
        ++pos;
      return pos > first;
    };

    if (peek() == '-')
      ++pos;

    if (peek() == '0')
      ++pos;
    else if (!digits())
      return false;

    if (peek() == '.') {
      ++pos;
      if (!digits())
        return false;
    }

    if (peek() == 'e' || peek() == 'E') {
      ++pos;
      if (peek() == '+' || peek() == '-')
        ++pos;
      if (!digits())
        return false;
    }

    value.type = Value::NUMBER;
    value.string.assign(text, start, pos - start);
    return true;
  }

  // Four hex digits after \u.
  bool parseHex4(unsigned &code) {
    code = 0;

    for (int i = 0; i < 4; ++i) {
      const char c = peek();
      code <<= 4;

      if (c >= '0' && c <= '9')
        code |= c - '0';
      else if (c >= 'a' && c <= 'f')
        code |= c - 'a' + 10;
      else if (c >= 'A' && c <= 'F')
        code |= c - 'A' + 10;
      else
        return false;

      ++pos;
    }

    return true;
  }

  // \uXXXX, with a surrogate pair for characters above U+FFFF.
  bool parseUnicodeEscape(std::string &out) {
    unsigned code;

    if (!parseHex4(code))
      return false;

    if (code >= 0xDC00 && code <= 0xDFFF) // low surrogate without high one
      return false;

    if (code >= 0xD800 && code <= 0xDBFF) {
      unsigned low;

      if (text.compare(pos, 2, "\\u"))
        return false;

      pos += 2;

      if (!parseHex4(low) || low < 0xDC00 || low > 0xDFFF)
        return false;

      code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
    }

    util::appendUTF8(out, code);
    return true;
  }

  bool parseString(std::string &out) {
    ++pos; // '"'

    while (!atEnd()) {
      const char c = text[pos++];

      if (c == '"')
        return true;

      // Control characters must be escaped.
      if (static_cast<unsigned char>(c) < 0x20)
        return false;

      if (c != '\\') {
        out += c;
        continue;
      }

      if (atEnd())
        return false;

      switch (text[pos++]) {
      case '"': out += '"'; break;
      case '\\': out += '\\'; break;
      case '/': out += '/'; break;
      case 'b': out += '\b'; break;
      case 'f': out += '\f'; break;
      case 'n': out += '\n'; break;
      case 'r': out += '\r'; break;
      case 't': out += '\t'; break;
      case 'u':
        if (!parseUnicodeEscape(out))
          return false;
        break;
      default:
        return false;
      }
    }

    return false; // no closing '"'
  }
};


// The rank of a character class and the character within it.
int getRank(char c) {
  if (c == '_')
    return 0;
  if (c >= '0' && c <= '9')
    return 2;
  if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))
    return 3;
  if (static_cast<unsigned char>(c) >= 0x80)
    return 4;
  return 1;
}

char toLower(char c) {
  return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

std::string escape(const std::string &text, bool escapeSlash = false) {
  std::string out = "\"";

  for (char c : text) {
    switch (c) {
    case '"': out += "\\\""; break;
    case '\\': out += "\\\\"; break;
    case '/': out += escapeSlash ? "\\/" : "/"; break;
    case '\n': out += "\\n"; break;
    case '\r': out += "\\r"; break;
    case '\t': out += "\\t"; break;
    case '\b': out += "\\b"; break;
    case '\f': out += "\\f"; break;
    default:
      if (static_cast<unsigned char>(c) < 0x20) {
        char buffer[8];
        snprintf(buffer, sizeof(buffer), "\\u%04x",
                 static_cast<unsigned>(static_cast<unsigned char>(c)));
        out += buffer;
      } else {
        out += c;
      }
    }
  }

  return out + "\"";
}

struct Writer {
  const WriteOptions &options;
  std::string out;

  // A line break and the indentation of a level, in the readable layout.
  void newLine(size_t level) {
    if (options.readable)
      out += "\n" + std::string(2 * level, ' ');
  }

  bool writeValue(const plist::Value &value, size_t level) {
    switch (value.type) {
    case plist::Value::STRING:
      out += escape(value.string, options.escapeSlash);
      return true;
    case plist::Value::INTEGER:
      out += value.string;
      return true;
    case plist::Value::REAL:
      return writeReal(value.string);
    case plist::Value::BOOLEAN:
      out += value.boolean ? "true" : "false";
      return true;
    case plist::Value::ARRAY:
    case plist::Value::DICT:
      return writeContainer(value, level);
    case plist::Value::NONE:
      out += "null";
      return true;
    default:
      out += "null";
      return !options.strict;
    }
  }

  bool writeReal(const std::string &text) {
    if (!options.strict) {
      out += text;
      return true;
    }

    const double real = strtod(text.c_str(), nullptr);

    if (!std::isfinite(real))
      return false;

    char buffer[32];
    snprintf(buffer, sizeof(buffer), "%.17g", real);
    out += buffer;
    return true;
  }

  bool writeContainer(const plist::Value &value, size_t level) {
    const bool dict = value.isDict();
    out += dict ? '{' : '[';

    // The readable layout has an empty line in an empty container.
    if (options.readable && !value.size())
      out += "\n";

    std::vector<size_t> order;

    for (size_t i = 0; i < value.size(); ++i)
      order.push_back(i);

    if (dict && options.readable) {
      std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        return options.lessKey(value.keys[a], value.keys[b]);
      });
    }

    for (size_t i = 0; i < order.size(); ++i) {
      if (i)
        out += ',';

      newLine(level + 1);

      if (dict) {
        out += escape(value.keys[order[i]], options.escapeSlash) +
               (options.readable ? " : " : ":");
      }

      if (!writeValue(value.values[order[i]], level + 1))
        return false;
    }

    newLine(level);
    out += dict ? '}' : ']';
    return true;
  }
};

void formatValue(const Value &value, size_t level, std::string &out) {
  switch (value.type) {
  case Value::NONE:
    out += "null";
    return;
  case Value::STRING:
    out += escape(value.string);
    return;
  case Value::NUMBER:
    out += value.string;
    return;
  case Value::BOOLEAN:
    out += value.boolean ? "true" : "false";
    return;
  case Value::OBJECT:
  case Value::ARRAY:
    break;
  }

  const bool object = value.isObject();
  out += object ? '{' : '[';

  for (size_t i = 0; i < value.size(); ++i) {
    out += (i ? ",\n" : "\n") + std::string(2 * (level + 1), ' ');

    if (object)
      out += escape(value.keys[i]) + ": ";

    formatValue(value.values[i], level + 1, out);
  }

  if (value.size())
    out += "\n" + std::string(2 * level, ' ');

  out += object ? '}' : ']';
}

} // unnamed namespace

const Value &Value::operator[](const char *key) const {
  if (type == OBJECT) {
    // The last member with this key counts, as with Clang and Apple's
    // CoreFoundation.
    for (size_t i = keys.size(); i > 0; --i) {
      if (keys[i - 1] == key)
        return values[i - 1];
    }
  }

  return NoValue;
}

const Value &Value::operator[](int index) const {
  if (type == ARRAY && index >= 0 && static_cast<size_t>(index) < size())
    return values[index];

  return NoValue;
}

bool parse(const std::string &text, Value &value, size_t maxValues,
           ParseError *error) {
  Parser parser(text, maxValues);
  Value result;

  // Read the whole input before changing value, which may own text.
  if (parser.parseValue(result, 0)) {
    parser.skipSpace();

    if (parser.atEnd()) {
      value = std::move(result);

      if (error)
        *error = PARSE_OK;

      return true;
    }
  }

  if (error)
    *error = parser.failure;

  value = Value();
  return false;
}

bool compareKeys(const std::string &a, const std::string &b) {
  const size_t length = std::min(a.size(), b.size());

  for (size_t i = 0; i < length; ++i) {
    const int rankA = getRank(a[i]);
    const int rankB = getRank(b[i]);

    if (rankA != rankB)
      return rankA < rankB;

    const char lowerA = toLower(a[i]);
    const char lowerB = toLower(b[i]);

    if (lowerA != lowerB)
      return static_cast<unsigned char>(lowerA) <
             static_cast<unsigned char>(lowerB);
  }

  if (a.size() != b.size())
    return a.size() < b.size();

  return a < b;
}

bool write(const plist::Value &value, const WriteOptions &options,
           std::string &text) {
  Writer writer = {options, std::string()};

  if (!writer.writeValue(value, 0))
    return false;

  text = std::move(writer.out);
  return true;
}

std::string write(const plist::Value &value) {
  std::string out;
  write(value, WriteOptions(), out);
  return out + "\n";
}

std::string writeCompact(const plist::Value &value) {
  WriteOptions options;
  options.readable = false;
  std::string out;
  write(value, options, out);
  return out;
}

std::string format(const Value &value) {
  std::string out;
  formatValue(value, 0, out);
  return out;
}

} // namespace json
