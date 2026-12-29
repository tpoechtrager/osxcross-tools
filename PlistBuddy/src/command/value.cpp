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

#include "command/value.h"

#include <stdio.h>
#include <stdlib.h>

#include "command/date.h"
#include "common/base/plist/convert.h"
#include "common/base/util/text.h"

namespace command {

namespace {

bool isBlankText(const std::string &text) {
  return text.find_first_not_of(" \t\n\r\f\v") == std::string::npos;
}

} // unnamed namespace

plist::Value::Type findType(const std::string &name) {
  static const struct {
    const char *name;
    plist::Value::Type type;
  } Types[] = {{"string", plist::Value::STRING},
               {"array", plist::Value::ARRAY},
               {"dict", plist::Value::DICT},
               {"bool", plist::Value::BOOLEAN},
               {"real", plist::Value::REAL},
               {"integer", plist::Value::INTEGER},
               {"date", plist::Value::DATE},
               {"data", plist::Value::DATA}};

  for (const auto &entry : Types) {
    if (util::asciiLower(name) == entry.name)
      return entry.type;
  }

  return plist::Value::NONE;
}

bool makeValue(plist::Value::Type type, const std::string &text,
               plist::Value &value, std::string &error) {
  char *end = nullptr;
  value = plist::Value();
  value.type = type;

  switch (type) {
  case plist::Value::STRING:
  case plist::Value::DATA:
    value.string = text;
    return true;
  case plist::Value::BOOLEAN: {
    const std::string lower = util::asciiLower(text);
    value.boolean = lower == "true" || lower == "yes" || lower == "1";
    return true;
  }
  case plist::Value::INTEGER: {
    // As atoi(), but stopping at the limits.
    const long long number = strtoll(text.c_str(), &end, 10);

    if (end == text.c_str() && !isBlankText(text)) {
      error = "Unrecognized Integer Format";
      return false;
    }

    value = plist::makeInteger(number);
    return true;
  }
  case plist::Value::REAL: {
    // Apple's tool keeps a float.
    const float number = strtof(text.c_str(), &end);

    if (end == text.c_str() && !isBlankText(text)) {
      error = "Unrecognized Real Format";
      return false;
    }

    char buffer[64];
    snprintf(buffer, sizeof(buffer), "%.17g", static_cast<double>(number));
    value.string = buffer;
    plist::canonicalize(value);
    return true;
  }
  case plist::Value::DATE:
    if (parseDate(text, value))
      return true;

    error = "Unrecognized Date Format";
    return false;
  default:
    return true;
  }
}

} // namespace command
