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
 *  exception for OpenSSL; see plutil/COPYING.                         *
 ***********************************************************************/

#include "output/print.h"

#include <algorithm>
#include <cmath>

#include <stdio.h>
#include <stdlib.h>

#include "output/order.h"

namespace output {

namespace {

// As NSNumber describes a double.
std::string formatReal(const std::string &text) {
  const double real = strtod(text.c_str(), nullptr);

  if (std::isnan(real))
    return "nan";

  if (std::isinf(real))
    return real < 0 ? "-inf" : "inf";

  char buffer[32];
  snprintf(buffer, sizeof(buffer), "%.16g", real);
  return buffer;
}

// "{length = 3, bytes = 0x000102}"; above 24 bytes only the first 16 and the
// last 8.
std::string formatData(const std::string &data) {
  std::string out = "{length = " + std::to_string(data.size()) +
                    ", bytes = 0x";
  auto hex = [&](size_t begin, size_t end) {
    static const char Digits[] = "0123456789abcdef";

    for (size_t i = begin; i < end; ++i) {
      const unsigned char byte = static_cast<unsigned char>(data[i]);
      out += Digits[byte >> 4];
      out += Digits[byte & 15];
    }
  };

  if (data.size() > 24) {
    hex(0, 16);
    out += " ... ";
    hex(data.size() - 8, data.size());
  } else {
    hex(0, data.size());
  }

  return out + "}";
}

void printValue(const plist::Value &value, const std::string &indent,
                std::string &out) {
  switch (value.type) {
  case plist::Value::NONE:
    out += "<null>";
    break;
  case plist::Value::STRING:
    out += "\"" + value.string + "\"";
    break;
  case plist::Value::INTEGER:
    out += value.string;
    break;
  case plist::Value::REAL:
    out += formatReal(value.string);
    break;
  case plist::Value::BOOLEAN:
    out += value.boolean ? "true" : "false";
    break;
  case plist::Value::DATE: {
    std::string date = value.string;
    std::replace(date.begin(), date.end(), 'T', ' ');

    if (!date.empty() && date.back() == 'Z')
      date.pop_back();

    out += date + " +0000";
    break;
  }
  case plist::Value::DATA:
    out += formatData(value.string);
    break;
  case plist::Value::UID:
    // Apple's text has addresses of the object in it.
    out += "<CFKeyedArchiverUID>{value = " + value.string + "}";
    break;
  case plist::Value::ARRAY: {
    out += "[\n";

    for (size_t i = 0; i < value.size(); ++i) {
      out += indent + "  " + std::to_string(i) + " => ";
      printValue(value.values[i], indent + "  ", out);
      out += "\n";
    }

    out += indent + "]";
    break;
  }
  case plist::Value::DICT: {
    out += "{\n";

    for (const size_t i : sortKeys(value)) {
      out += indent + "  \"" + value.keys[i] + "\" => ";
      printValue(value.values[i], indent + "  ", out);
      out += "\n";
    }

    out += indent + "}";
    break;
  }
  }
}

} // unnamed namespace

std::string print(const plist::Value &value) {
  std::string out;
  printValue(value, std::string(), out);
  return out + "\n";
}

} // namespace output
