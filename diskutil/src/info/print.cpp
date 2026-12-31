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
 *  exception for OpenSSL; see diskutil/COPYING.                       *
 ***********************************************************************/

#include "info/print.h"
#include "common/base/util/text.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace info {

namespace {

std::string cleanString(const std::string &text) {
  std::string result;

  for (size_t at = 0; at < text.size();) {
    uint32_t code = 0;
    const size_t length = util::decodeUTF8(text, at, code);
    const bool allowed =
        length &&
        (code >= 0x20 || code == '\t' || code == '\n' || code == '\r') &&
        code != 0xfffe && code != 0xffff;

    if (allowed)
      result.append(text, at, length);
    else
      result += "\xef\xbf\xbd";

    at += length ? length : 1;
  }

  return result;
}

std::string formatScalar(const plist::Value &value) {
  if (value.type != plist::Value::REAL)
    return util::escapeControls(value.string);

  // The text has less digits than the property list.
  char text[32];
  snprintf(text, sizeof(text), "%.7g", strtod(value.string.c_str(), nullptr));
  return text;
}

void printMembers(const plist::Value &dict, const char *indent,
                  std::ostream &out) {
  for (size_t i = 0; i < dict.size(); ++i)
    out << indent << dict.keys[i] << ": " << formatScalar(dict.values[i])
        << '\n';
}

} // unnamed namespace

plist::Value cleanForXML(const plist::Value &facts) {
  plist::Value result = facts;

  if (result.isString())
    result.string = cleanString(result.string);

  for (plist::Value &value : result.values)
    value = cleanForXML(value);

  return result;
}

void printText(const plist::Value &facts, std::ostream &out) {
  for (size_t i = 0; i < facts.size(); ++i) {
    const std::string &key = facts.keys[i];
    const plist::Value &value = facts.values[i];

    if (value.isDict()) {
      out << "\n\t" << key << ":\n";
      printMembers(value, "\t\t", out);
    } else if (value.isArray()) {
      out << "\n\t" << key << '\n';

      for (size_t n = 0; n < value.size(); ++n) {
        out << "\t\t" << n << ":\n";
        printMembers(value.values[n], "\t\t\t", out);
      }
    } else {
      out << key << ": " << formatScalar(value) << '\n';
    }
  }
}

} // namespace info
