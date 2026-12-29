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

#include "output/raw.h"

#include <stdio.h>
#include <stdlib.h>

#include "common/base/util/text.h"
#include "output/order.h"

namespace output {

namespace {

// As printf("%f"), with all digits of large numbers.
std::string formatReal(const std::string &text) {
  const double real = strtod(text.c_str(), nullptr);
  std::string out(400, '\0');
  const int size = snprintf(&out[0], out.size(), "%f", real);
  out.resize(static_cast<size_t>(size));
  return out;
}

} // unnamed namespace

bool raw(const plist::Value &value, std::string &text) {
  switch (value.type) {
  case plist::Value::STRING:
  case plist::Value::INTEGER:
  case plist::Value::DATE:
    text = value.string;
    return true;
  case plist::Value::REAL:
    text = formatReal(value.string);
    return true;
  case plist::Value::BOOLEAN:
    text = value.boolean ? "true" : "false";
    return true;
  case plist::Value::DATA:
    text = util::encodeBase64(value.string);
    return true;
  case plist::Value::ARRAY:
    text = std::to_string(value.size());
    return true;
  case plist::Value::DICT: {
    text.clear();
    const char *separator = "";

    for (const size_t i : sortKeys(value)) {
      text += separator + value.keys[i];
      separator = "\n";
    }

    return true;
  }
  default:
    return false;
  }
}

std::string getTypeName(const plist::Value &value) {
  switch (value.type) {
  case plist::Value::STRING:
    return "string";
  case plist::Value::INTEGER:
    return "integer";
  case plist::Value::REAL:
    return "float";
  case plist::Value::BOOLEAN:
    return "bool";
  case plist::Value::DATE:
    return "date";
  case plist::Value::DATA:
    return "data";
  case plist::Value::ARRAY:
    return "array";
  case plist::Value::DICT:
    return "dictionary";
  default:
    return std::string();
  }
}

} // namespace output
