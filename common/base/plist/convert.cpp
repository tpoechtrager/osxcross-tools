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

#include "common/base/plist/convert.h"

#include <cmath>
#include <utility>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "common/base/json/json.h"

namespace plist {
namespace {

std::string canonicalInteger(const std::string &text) {
  const bool negative = !text.empty() && text[0] == '-';
  size_t pos = !text.empty() && (text[0] == '+' || text[0] == '-');
  const bool hex = !text.compare(pos, 2, "0x") || !text.compare(pos, 2, "0X");
  const unsigned long long magnitude =
      strtoull(text.c_str() + pos, nullptr, hex ? 16 : 10);
  return (negative && magnitude ? "-" : "") + std::to_string(magnitude);
}

std::string canonicalReal(const std::string &text) {
  const double real = strtod(text.c_str(), nullptr);

  if (std::isnan(real))
    return "nan";

  if (std::isinf(real))
    return real < 0 ? "-infinity" : "+infinity";

  // The sign stays for JSON and -p; writeXML() leaves it out.
  if (real == 0)
    return std::signbit(real) ? "-0.0" : "0.0";

  char buffer[32];
  snprintf(buffer, sizeof(buffer), "%.17g", real);
  return buffer;
}

// Whether a JSON number without fraction and exponent fits into an INTEGER.
bool isSmallInteger(const std::string &text) {
  const bool negative = text[0] == '-';
  const std::string limit = negative ? "9223372036854775808"
                                     : "18446744073709551615";
  const std::string digits = text.substr(negative);
  return digits.find_first_not_of("0123456789") == std::string::npos &&
         (digits.size() < limit.size() ||
          (digits.size() == limit.size() && digits <= limit));
}

Value fromJSON(const json::Value &from) {
  Value to;

  switch (from.type) {
  case json::Value::NONE:
    break;
  case json::Value::STRING:
    to = makeString(from.string);
    break;
  case json::Value::NUMBER:
    to.type = isSmallInteger(from.string) ? Value::INTEGER : Value::REAL;
    to.string = from.string;
    break;
  case json::Value::BOOLEAN:
    to = makeBoolean(from.boolean);
    break;
  case json::Value::OBJECT:
  case json::Value::ARRAY:
    to.type = from.isObject() ? Value::DICT : Value::ARRAY;
    to.keys = from.keys;

    for (const json::Value &member : from.values)
      to.values.push_back(fromJSON(member));
    break;
  }

  return to;
}

// Without comments, and without a comma in front of a closing bracket. They are
// replaced by spaces, so that positions stay.
std::string relaxJSON(const std::string &text) {
  std::string out = text;
  size_t comma = std::string::npos;

  for (size_t i = 0; i < out.size(); ++i) {
    const char c = out[i];

    if (c == '"') {
      comma = std::string::npos;

      for (++i; i < out.size() && out[i] != '"'; ++i)
        i += out[i] == '\\';
    } else if (c == '/' && i + 1 < out.size() &&
               (out[i + 1] == '/' || out[i + 1] == '*')) {
      const bool line = out[i + 1] == '/';
      size_t end = out.find(line ? "\n" : "*/", i + 2);

      if (end == std::string::npos) {
        if (!line)
          break; // left for the parser to refuse

        end = out.size();
      } else if (!line) {
        end += 2;
      }

      for (; i < end; ++i)
        out[i] = ' ';

      --i;
    } else if (c == ',') {
      comma = i;
    } else if (c == ']' || c == '}') {
      if (comma != std::string::npos)
        out[comma] = ' ';

      comma = std::string::npos;
    } else if (c != ' ' && c != '\t' && c != '\n' && c != '\r') {
      comma = std::string::npos;
    }
  }

  return out;
}

} // unnamed namespace

void canonicalize(Value &value) {
  if (value.type == Value::INTEGER || value.type == Value::UID)
    value.string = canonicalInteger(value.string);
  else if (value.type == Value::REAL)
    value.string = canonicalReal(value.string);
  else if (value.type == Value::DATE)
    normalizeDate(value.string);

  for (Value &member : value.values)
    canonicalize(member);
}

bool parseJSON(const std::string &text, Value &value, std::string &error) {
  json::Value parsed;
  json::ParseError failure;

  if (!json::parse(relaxJSON(text), parsed, SIZE_MAX, &failure)) {
    value = Value();
    error = failure == json::PARSE_TOO_DEEP ? "Values are nested too deeply"
                                            : "Invalid JSON";

    if (text.empty())
      error = "Unable to parse empty data";

    return false;
  }

  value = fromJSON(parsed);
  canonicalize(value);
  return true;
}

} // namespace plist
