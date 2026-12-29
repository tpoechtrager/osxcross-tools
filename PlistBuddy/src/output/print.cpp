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

#include "output/print.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "command/date.h"

namespace output {

namespace {

void add(const plist::Value &value, size_t indent, std::string &out) {
  switch (value.type) {
  case plist::Value::STRING:
  case plist::Value::DATA:
    out += value.string;
    break;
  case plist::Value::INTEGER:
    // Numbers above the signed range come out negative, as by Apple's tool.
    out += value.string.compare(0, 1, "-")
               ? std::to_string(static_cast<long long>(
                     strtoull(value.string.c_str(), nullptr, 10)))
               : value.string;
    break;
  case plist::Value::REAL: {
    char buffer[64];
    snprintf(buffer, sizeof(buffer), "%f",
             static_cast<double>(static_cast<float>(
                 strtod(value.string.c_str(), nullptr))));
    out += buffer;
    break;
  }
  case plist::Value::BOOLEAN:
    out += value.boolean ? "true" : "false";
    break;
  case plist::Value::DATE:
    out += command::formatDate(value);
    break;
  case plist::Value::DICT:
  case plist::Value::ARRAY:
    out += value.isDict() ? "Dict {\n" : "Array {\n";

    for (size_t i = 0; i < value.size(); ++i) {
      out.append(indent + 4, ' ');

      if (value.isDict())
        out += value.keys[i] + " = ";

      add(value.values[i], indent + 4, out);
      out += "\n";
    }

    out.append(indent, ' ');
    out += "}";
    break;
  default:
    out += "Unprintable Data";
  }
}

} // unnamed namespace

std::string print(const plist::Value &value) {
  std::string out;
  add(value, 0, out);
  return out;
}

} // namespace output
