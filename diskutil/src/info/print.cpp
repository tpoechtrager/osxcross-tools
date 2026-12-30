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

#include <cstdio>
#include <cstdlib>
#include <string>

namespace info {

namespace {

std::string formatScalar(const plist::Value &value) {
  if (value.type != plist::Value::REAL)
    return value.string;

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
      out << key << ": " << value.string << '\n';
    }
  }
}

} // namespace info
