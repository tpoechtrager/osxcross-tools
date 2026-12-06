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


#include "json/json.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

namespace json {
namespace {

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

std::string escape(const std::string &text) {
  std::string out = "\"";

  for (char c : text) {
    switch (c) {
    case '"': out += "\\\""; break;
    case '\\': out += "\\\\"; break;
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

void writeValue(const plist::Value &value, size_t level, std::string &out) {
  const std::string indent(2 * (level + 1), ' ');
  const std::string closeIndent(2 * level, ' ');

  switch (value.type) {
  case plist::Value::STRING:
    out += escape(value.string);
    break;
  case plist::Value::INTEGER:
  case plist::Value::REAL:
    out += value.string;
    break;
  case plist::Value::BOOLEAN:
    out += value.boolean ? "true" : "false";
    break;
  case plist::Value::ARRAY:
    if (value.values.empty()) {
      out += "[\n\n" + closeIndent + "]";
      break;
    }

    out += "[\n";

    for (size_t i = 0; i < value.size(); ++i) {
      out += indent;
      writeValue(value.values[i], level + 1, out);
      out += i + 1 < value.size() ? ",\n" : "\n";
    }

    out += closeIndent + "]";
    break;
  case plist::Value::DICT: {
    if (value.values.empty()) {
      out += "{\n\n" + closeIndent + "}";
      break;
    }

    std::vector<size_t> order;

    for (size_t i = 0; i < value.size(); ++i)
      order.push_back(i);

    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
      return compareKeys(value.keys[a], value.keys[b]);
    });

    out += "{\n";

    for (size_t i = 0; i < order.size(); ++i) {
      out += indent + escape(value.keys[order[i]]) + " : ";
      writeValue(value.values[order[i]], level + 1, out);
      out += i + 1 < order.size() ? ",\n" : "\n";
    }

    out += closeIndent + "}";
    break;
  }
  default:
    out += "null";
  }
}

} // unnamed namespace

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

std::string write(const plist::Value &value) {
  std::string out;
  writeValue(value, 0, out);
  return out + "\n";
}

} // namespace json
