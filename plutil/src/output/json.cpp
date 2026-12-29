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
 *  exception for OpenSSL; see plutil/COPYING.                   *
 ***********************************************************************/

#include "output/json.h"

#include <cmath>

#include <stdio.h>
#include <stdlib.h>

#include "output/order.h"

namespace output {

namespace {

std::string quote(const std::string &text) {
  std::string out = "\"";

  for (char c : text) {
    switch (c) {
    case '"': out += "\\\""; break;
    case '\\': out += "\\\\"; break;
    case '/': out += "\\/"; break;
    case '\b': out += "\\b"; break;
    case '\t': out += "\\t"; break;
    case '\n': out += "\\n"; break;
    case '\f': out += "\\f"; break;
    case '\r': out += "\\r"; break;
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
  bool readable;
  std::string out;

  // A line break and the indentation of a level, in the readable layout.
  void newLine(size_t level) {
    if (readable)
      out += "\n" + std::string(2 * level, ' ');
  }

  bool write(const plist::Value &value, size_t level) {
    switch (value.type) {
    case plist::Value::NONE:
      out += "null";
      return true;
    case plist::Value::STRING:
      out += quote(value.string);
      return true;
    case plist::Value::INTEGER:
      out += value.string;
      return true;
    case plist::Value::REAL: {
      const double real = strtod(value.string.c_str(), nullptr);

      if (!std::isfinite(real))
        return false;

      char buffer[32];
      snprintf(buffer, sizeof(buffer), "%.17g", real);
      out += buffer;
      return true;
    }
    case plist::Value::BOOLEAN:
      out += value.boolean ? "true" : "false";
      return true;
    case plist::Value::ARRAY:
    case plist::Value::DICT:
      return writeContainer(value, level);
    default:
      return false;
    }
  }

  bool writeContainer(const plist::Value &value, size_t level) {
    const bool dict = value.isDict();
    out += dict ? '{' : '[';

    // The readable layout has an empty line in an empty container.
    if (readable && !value.size())
      out += "\n";

    std::vector<size_t> order;

    if (dict && readable) {
      order = sortKeys(value);
    } else {
      for (size_t i = 0; i < value.size(); ++i)
        order.push_back(i);
    }

    for (size_t i = 0; i < order.size(); ++i) {
      if (i)
        out += ',';

      newLine(level + 1);

      if (dict) {
        out += quote(value.keys[order[i]]) + (readable ? " : " : ":");
      }

      if (!write(value.values[order[i]], level + 1))
        return false;
    }

    newLine(level);
    out += dict ? '}' : ']';
    return true;
  }
};

} // unnamed namespace

bool writeJSON(const plist::Value &value, bool readable, std::string &text) {
  Writer writer = {readable, std::string()};

  if ((!value.isDict() && !value.isArray()) || !writer.write(value, 0))
    return false;

  text = writer.out;
  return true;
}

} // namespace output
